/*
 * Copyright 2026 UBports Foundation
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * Fast-path for Qt 6.12 / Chromium 140's PDFium Linux font matching.
 *
 * Background:
 * In Chromium 140 (shipped with Qt 6.12), PDFium's Linux FPDF_SYSFONTINFO
 * implementation enumerates every installed font via FontService ->
 * pdf_fontconfig_matching.cc -> FcFontSort(nullptr, pattern, FcFalse, nullptr, &result)
 * whenever a PDF document opens. On Linux desktops with large font sets
 * (e.g. Ubuntu 24.04 with fonts-noto-extra: 2,600+ fonts and ~300 MB of CJK .ttc
 * collections), calling un-trimmed FcFontSort O(N) times triggers O(N^2) pattern
 * scoring and hundreds of redundant opens of 20-27 MB CJK .ttc collections,
 * stalling every PDF open on a blank screen for 10-12 seconds.
 *
 * This interposer only accelerates the exact signature called by
 * libQt6WebEngineCore's pdf_fontconfig_matching.cc (config == nullptr,
 * trim == FcFalse, csp == nullptr, return address inside Qt6WebEngineCore).
 * All other Fontconfig callers (QtGui, Skia web font fallback, etc.) are
 * forwarded directly to libfontconfig's real FcFontSort.
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <sys/stat.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using FcConfig = void;
using FcPattern = void;
using FcObjectSet = void;
using FcCharSet = void;
using FcLangSet = void;
using FcStrList = void;
using FcResult = int;
using FcBool = int;
using FcChar8 = unsigned char;

struct FcFontSet {
    int nfont;
    int sfont;
    FcPattern **fonts;
};

struct FcStrSet {
    int nstr;
    int sstr;
    FcChar8 **strs;
};

constexpr FcResult kFcResultMatch = 0;
constexpr FcResult kFcResultNoMatch = 1;

using FcFontSortFn = FcFontSet *(*)(FcConfig *, FcPattern *, FcBool, FcCharSet **, FcResult *);
using FcFontListFn = FcFontSet *(*)(FcConfig *, FcPattern *, FcObjectSet *);
using FcPatternCreateFn = FcPattern *(*)();
using FcPatternDestroyFn = void (*)(FcPattern *);
using FcPatternDuplicateFn = FcPattern *(*)(const FcPattern *);
using FcObjectSetBuildFn = FcObjectSet *(*)(const char *, ...);
using FcObjectSetDestroyFn = void (*)(FcObjectSet *);
using FcFontSetCreateFn = FcFontSet *(*)();
using FcFontSetAddFn = FcBool (*)(FcFontSet *, FcPattern *);
using FcFontSetDestroyFn = void (*)(FcFontSet *);
using FcPatternGetStringFn = FcResult (*)(const FcPattern *, const char *, int, FcChar8 **);
using FcPatternGetIntegerFn = FcResult (*)(const FcPattern *, const char *, int, int *);
using FcPatternGetBoolFn = FcResult (*)(const FcPattern *, const char *, int, FcBool *);
using FcPatternGetCharSetFn = FcResult (*)(const FcPattern *, const char *, int, FcCharSet **);
using FcPatternGetLangSetFn = FcResult (*)(const FcPattern *, const char *, int, FcLangSet **);
using FcLangSetGetLangsFn = FcStrSet *(*)(const FcLangSet *);
using FcStrListCreateFn = FcStrList *(*)(FcStrSet *);
using FcStrListNextFn = FcChar8 *(*)(FcStrList *);
using FcStrListDoneFn = void (*)(FcStrList *);
using FcStrSetDestroyFn = void (*)(FcStrSet *);

struct FontEntry {
    FcPattern *pat = nullptr;
    int weight = 80;
    int slant = 0;
    bool isLargeTtc = false;
};

struct FontconfigApi {
    FcFontSortFn sort = nullptr;
    FcFontListFn list = nullptr;
    FcPatternCreateFn patCreate = nullptr;
    FcPatternDestroyFn patDestroy = nullptr;
    FcPatternDuplicateFn patDup = nullptr;
    FcObjectSetBuildFn osBuild = nullptr;
    FcObjectSetDestroyFn osDestroy = nullptr;
    FcFontSetCreateFn setCreate = nullptr;
    FcFontSetAddFn setAdd = nullptr;
    FcFontSetDestroyFn setDestroy = nullptr;
    FcPatternGetStringFn getStr = nullptr;
    FcPatternGetIntegerFn getInt = nullptr;
    FcPatternGetBoolFn getBool = nullptr;
    FcPatternGetCharSetFn getCharSet = nullptr;
    FcPatternGetLangSetFn getLangSet = nullptr;
    FcLangSetGetLangsFn lsGetLangs = nullptr;
    FcStrListCreateFn strListCreate = nullptr;
    FcStrListNextFn strListNext = nullptr;
    FcStrListDoneFn strListDone = nullptr;
    FcStrSetDestroyFn strSetDestroy = nullptr;
    bool indexReady = false;
    bool disabled = false;
};

struct CallsiteState {
    bool inWebEngineCore = false;
    bool isWebFallback = false;
    bool isPdfSweep = false;
    std::chrono::steady_clock::time_point windowStart{};
    std::unordered_set<std::string> recentFamilies;
};

std::once_flag g_apiInitOnce;
std::once_flag g_indexInitOnce;
FontconfigApi g_api;
std::unordered_map<std::string, std::vector<FontEntry>> g_byName;
std::mutex g_fallbackMu;
std::unordered_map<std::string, std::vector<FcPattern *>> g_fallbackCache;
std::mutex g_callsiteMu;
std::unordered_map<void *, CallsiteState> g_callsites;
std::atomic<void *> g_pdfSweepRetAddr{nullptr};

void *resolveFcSym(void *fcHandle, const char *name)
{
    void *sym = dlsym(RTLD_NEXT, name);
    if (!sym && fcHandle) {
        sym = dlsym(fcHandle, name);
    }
    return sym;
}

void initApi()
{
    const char *disableEnv = std::getenv("MORPH_DISABLE_PDF_FONT_FASTPATH");
    g_api.disabled = (disableEnv && disableEnv[0] == '1');

    void *fcHandle = dlopen("libfontconfig.so.1", RTLD_LAZY | RTLD_NOLOAD);
    if (!fcHandle) {
        fcHandle = dlopen("libfontconfig.so.1", RTLD_LAZY | RTLD_GLOBAL);
    }

    g_api.sort = reinterpret_cast<FcFontSortFn>(resolveFcSym(fcHandle, "FcFontSort"));
    g_api.list = reinterpret_cast<FcFontListFn>(resolveFcSym(fcHandle, "FcFontList"));
    g_api.patCreate = reinterpret_cast<FcPatternCreateFn>(resolveFcSym(fcHandle, "FcPatternCreate"));
    g_api.patDestroy = reinterpret_cast<FcPatternDestroyFn>(resolveFcSym(fcHandle, "FcPatternDestroy"));
    g_api.patDup = reinterpret_cast<FcPatternDuplicateFn>(resolveFcSym(fcHandle, "FcPatternDuplicate"));
    g_api.osBuild = reinterpret_cast<FcObjectSetBuildFn>(resolveFcSym(fcHandle, "FcObjectSetBuild"));
    g_api.osDestroy = reinterpret_cast<FcObjectSetDestroyFn>(resolveFcSym(fcHandle, "FcObjectSetDestroy"));
    g_api.setCreate = reinterpret_cast<FcFontSetCreateFn>(resolveFcSym(fcHandle, "FcFontSetCreate"));
    g_api.setAdd = reinterpret_cast<FcFontSetAddFn>(resolveFcSym(fcHandle, "FcFontSetAdd"));
    g_api.setDestroy = reinterpret_cast<FcFontSetDestroyFn>(resolveFcSym(fcHandle, "FcFontSetDestroy"));
    g_api.getStr = reinterpret_cast<FcPatternGetStringFn>(resolveFcSym(fcHandle, "FcPatternGetString"));
    g_api.getInt = reinterpret_cast<FcPatternGetIntegerFn>(resolveFcSym(fcHandle, "FcPatternGetInteger"));
    g_api.getBool = reinterpret_cast<FcPatternGetBoolFn>(resolveFcSym(fcHandle, "FcPatternGetBool"));
    g_api.getCharSet = reinterpret_cast<FcPatternGetCharSetFn>(resolveFcSym(fcHandle, "FcPatternGetCharSet"));
    g_api.getLangSet = reinterpret_cast<FcPatternGetLangSetFn>(resolveFcSym(fcHandle, "FcPatternGetLangSet"));
    g_api.lsGetLangs = reinterpret_cast<FcLangSetGetLangsFn>(resolveFcSym(fcHandle, "FcLangSetGetLangs"));
    g_api.strListCreate = reinterpret_cast<FcStrListCreateFn>(resolveFcSym(fcHandle, "FcStrListCreate"));
    g_api.strListNext = reinterpret_cast<FcStrListNextFn>(resolveFcSym(fcHandle, "FcStrListNext"));
    g_api.strListDone = reinterpret_cast<FcStrListDoneFn>(resolveFcSym(fcHandle, "FcStrListDone"));
    g_api.strSetDestroy = reinterpret_cast<FcStrSetDestroyFn>(resolveFcSym(fcHandle, "FcStrSetDestroy"));
}

std::string toLowerAscii(const char *s)
{
    std::string out;
    if (!s) {
        return out;
    }
    out.reserve(std::strlen(s));
    for (; *s; ++s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return out;
}

bool hasSupportedPdfFontExt(const char *file, bool *isTtc)
{
    if (isTtc) {
        *isTtc = false;
    }
    if (!file) {
        return false;
    }
    const std::size_t len = std::strlen(file);
    if (len < 4) {
        return false;
    }
    const char *ext = file + len - 4;
    if (strcasecmp(ext, ".ttc") == 0) {
        if (isTtc) {
            *isTtc = true;
        }
        return true;
    }
    return strcasecmp(ext, ".ttf") == 0
        || strcasecmp(ext, ".otf") == 0
        || strcasecmp(ext, ".pfb") == 0
        || strcasecmp(ext, ".pfa") == 0;
}

bool isCanonicalCjkFamily(const std::string &lower)
{
    return lower == "noto sans cjk sc"
        || lower == "noto serif cjk sc";
}

void initFontIndex()
{
    if (!g_api.list || !g_api.patCreate || !g_api.patDestroy || !g_api.patDup
        || !g_api.osBuild || !g_api.osDestroy || !g_api.setCreate || !g_api.setAdd
        || !g_api.setDestroy || !g_api.getStr || !g_api.getInt || !g_api.getBool) {
        return;
    }

    FcPattern *empty = g_api.patCreate();
    if (!empty) {
        return;
    }
    FcObjectSet *os = g_api.osBuild(
        "family", "fullname", "postscriptname", "file", "index",
        "weight", "slant", "scalable", "fontformat",
        static_cast<const char *>(nullptr));
    if (!os) {
        g_api.patDestroy(empty);
        return;
    }

    FcFontSet *fs = g_api.list(nullptr, empty, os);
    g_api.osDestroy(os);
    g_api.patDestroy(empty);
    if (!fs) {
        return;
    }

    std::unordered_map<std::string, bool> largeFileCache;
    for (int i = 0; i < fs->nfont; ++i) {
        FcPattern *fp = fs->fonts[i];
        FcBool scalable = 1;
        g_api.getBool(fp, "scalable", 0, &scalable);
        if (!scalable) {
            continue;
        }
        FcChar8 *file = nullptr;
        if (g_api.getStr(fp, "file", 0, &file) != kFcResultMatch || !file) {
            continue;
        }
        bool isTtc = false;
        if (!hasSupportedPdfFontExt(reinterpret_cast<const char *>(file), &isTtc)) {
            continue;
        }
        bool isLargeTtc = false;
        if (isTtc) {
            const std::string fileStr(reinterpret_cast<const char *>(file));
            auto lit = largeFileCache.find(fileStr);
            if (lit != largeFileCache.end()) {
                isLargeTtc = lit->second;
            } else {
                struct stat st {};
                isLargeTtc = (::stat(fileStr.c_str(), &st) == 0 && st.st_size > 8 * 1024 * 1024);
                largeFileCache.emplace(fileStr, isLargeTtc);
            }
        }

        int weight = 80;
        int slant = 0;
        g_api.getInt(fp, "weight", 0, &weight);
        g_api.getInt(fp, "slant", 0, &slant);

        FcPattern *dup = g_api.patDup(fp);
        if (!dup) {
            continue;
        }
        FontEntry ent{dup, weight, slant, isLargeTtc};
        for (const char *prop : {"family", "fullname", "postscriptname"}) {
            for (int k = 0; k < 8; ++k) {
                FcChar8 *s = nullptr;
                if (g_api.getStr(fp, prop, k, &s) != kFcResultMatch || !s) {
                    break;
                }
                g_byName[toLowerAscii(reinterpret_cast<const char *>(s))].push_back(ent);
            }
        }
    }
    g_api.setDestroy(fs);
    g_api.indexReady = !g_byName.empty();
}

bool isWebFallbackPattern(FcPattern *p)
{
    if (!p) {
        return true;
    }
    if (g_api.getCharSet) {
        FcCharSet *cs = nullptr;
        if (g_api.getCharSet(p, "charset", 0, &cs) == kFcResultMatch && cs != nullptr) {
            return true;
        }
    }
    if (g_api.getBool) {
        FcBool color = 0;
        if (g_api.getBool(p, "color", 0, &color) == kFcResultMatch && color != 0) {
            return true;
        }
    }
    // PDFium's MatchFontFaceWithFallback always attaches an FcLangSet via
    // FcPatternAddLangSet(pattern, FC_LANG, langset), whereas Chromium's
    // FallbackFontSetCache::GetFontSetForLocale either deletes FC_LANG (empty
    // locale) or attaches it as FcTypeString (non-empty locale), so
    // FcPatternGetLangSet never returns FcResultMatch for web fallback queries.
    if (g_api.getLangSet) {
        FcLangSet *ls = nullptr;
        if (g_api.getLangSet(p, "lang", 0, &ls) != kFcResultMatch || ls == nullptr) {
            return true;
        }
    }
    return false;
}

/*
 * Distinguish PDFium's bulk EnumFonts/MapFont FcFontSort loop from Chromium's
 * Blink/Skia web font fallback (ui/gfx/font_fallback_linux.cc).
 *
 * Both live in libQt6WebEngineCore.so and call FcFontSort(nullptr, p, FcFalse,
 * nullptr, &result), with two clear differences:
 *  - Web fallback (FallbackFontSetCache::GetFontSetForLocale) requires the
 *    FULL sorted font list (Arabic, CJK, Hebrew, Devanagari, Emoji, etc.) and
 *    never passes FC_LANG as an FcLangSet (it either removes FC_LANG or passes
 *    a string, and may also pass charset/color).
 *  - PDFium's pdf_fontconfig_matching.cc (MatchFontFaceWithFallback) always
 *    passes FC_LANG as an FcLangSet, enumerates hundreds of distinct installed
 *    font families in a tight burst from its own callsite, and only reads
 *    fonts[0].
 *
 * We therefore forward all calls to real libfontconfig unless a single
 * Qt6WebEngineCore callsite (never seen with web-fallback pattern traits)
 * passes an FcLangSet and exhibits a rapid bulk enumeration burst (>= 8
 * distinct families within 2 seconds).
 */
bool shouldUsePdfFastPath(void *retAddr, FcPattern *p)
{
    if (!retAddr || !p) {
        return false;
    }

    const bool isWebQuery = isWebFallbackPattern(p);
    void *cachedPdf = g_pdfSweepRetAddr.load(std::memory_order_acquire);
    if (cachedPdf && retAddr == cachedPdf) {
        return !isWebQuery;
    }

    FcChar8 *fam0 = nullptr;
    if (g_api.getStr) {
        g_api.getStr(p, "family", 0, &fam0);
    }
    const std::string famKey = toLowerAscii(reinterpret_cast<const char *>(fam0));

    std::lock_guard<std::mutex> lk(g_callsiteMu);
    auto it = g_callsites.find(retAddr);
    if (it == g_callsites.end()) {
        CallsiteState st;
        Dl_info info{};
        if (dladdr(retAddr, &info) != 0 && info.dli_fname
            && std::strstr(info.dli_fname, "Qt6WebEngineCore") != nullptr) {
            st.inWebEngineCore = true;
        }
        it = g_callsites.emplace(retAddr, std::move(st)).first;
    }

    CallsiteState &st = it->second;
    if (!st.inWebEngineCore) {
        return false;
    }
    if (isWebQuery) {
        st.isWebFallback = true;
        return false;
    }
    if (st.isWebFallback) {
        return false;
    }
    if (st.isPdfSweep) {
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (st.recentFamilies.empty()
        || (now - st.windowStart) > std::chrono::milliseconds(2000)) {
        st.windowStart = now;
        st.recentFamilies.clear();
    }
    if (!famKey.empty()) {
        st.recentFamilies.insert(famKey);
    }
    if (st.recentFamilies.size() >= 8) {
        st.isPdfSweep = true;
        st.recentFamilies.clear();
        if (!g_pdfSweepRetAddr.load(std::memory_order_relaxed)) {
            g_pdfSweepRetAddr.store(retAddr, std::memory_order_release);
        }
        return true;
    }
    return false;
}

std::string extractLangKey(FcPattern *p)
{
    if (!g_api.getLangSet || !g_api.lsGetLangs || !g_api.strListCreate
        || !g_api.strListNext || !g_api.strListDone || !g_api.strSetDestroy) {
        return {};
    }
    FcLangSet *ls = nullptr;
    if (g_api.getLangSet(p, "lang", 0, &ls) != kFcResultMatch || !ls) {
        return {};
    }
    FcStrSet *ss = g_api.lsGetLangs(ls);
    if (!ss) {
        return {};
    }
    FcStrList *sl = g_api.strListCreate(ss);
    std::string out;
    if (sl) {
        while (FcChar8 *s = g_api.strListNext(sl)) {
            if (!out.empty()) {
                out.push_back(',');
            }
            out.append(reinterpret_cast<const char *>(s));
        }
        g_api.strListDone(sl);
    }
    g_api.strSetDestroy(ss);
    return out;
}

} // namespace

extern "C" __attribute__((visibility("default")))
FcFontSet *FcFontSort(FcConfig *config, FcPattern *p, FcBool trim, FcCharSet **csp, FcResult *result)
{
    std::call_once(g_apiInitOnce, initApi);
    if (!g_api.sort) {
        if (result) {
            *result = kFcResultNoMatch;
        }
        return nullptr;
    }

    if (g_api.disabled || config != nullptr || trim != 0 || csp != nullptr || !p
        || !shouldUsePdfFastPath(__builtin_return_address(0), p)) {
        return g_api.sort(config, p, trim, csp, result);
    }

    std::call_once(g_indexInitOnce, initFontIndex);
    if (!g_api.indexReady) {
        return g_api.sort(config, p, trim, csp, result);
    }

    int wantWeight = 80;
    int wantSlant = 0;
    int wantSpacing = -1;
    g_api.getInt(p, "weight", 0, &wantWeight);
    g_api.getInt(p, "slant", 0, &wantSlant);
    g_api.getInt(p, "spacing", 0, &wantSpacing);

    const std::string langKey = extractLangKey(p);
    const bool isCjkLang = (langKey.find("ja") != std::string::npos
                            || langKey.find("zh") != std::string::npos
                            || langKey.find("ko") != std::string::npos);

    FcChar8 *fam0 = nullptr;
    g_api.getStr(p, "family", 0, &fam0);
    const std::string fam0Lower = toLowerAscii(reinterpret_cast<const char *>(fam0));

    // 1. O(1) lookup along the Fontconfig-substituted family priority list.
    for (int idx = 0; idx < 32; ++idx) {
        FcChar8 *fam = nullptr;
        if (g_api.getStr(p, "family", idx, &fam) != kFcResultMatch || !fam) {
            break;
        }
        auto it = g_byName.find(toLowerAscii(reinterpret_cast<const char *>(fam)));
        if (it == g_byName.end() || it->second.empty()) {
            continue;
        }

        const FontEntry *best = &it->second[0];
        int bestScore = 1000000;
        for (const auto &entry : it->second) {
            const int score = std::abs(entry.weight - wantWeight)
                              + (entry.slant != wantSlant ? 500 : 0);
            if (score < bestScore) {
                bestScore = score;
                best = &entry;
            }
        }

        // Skip redundant bulk opens of 20-27 MB CJK .ttc collections during
        // PDFium's non-CJK EnumFonts sweep while preserving full CJK matching
        // whenever a CJK charset/language is requested (plus canonical regular
        // Noto Sans/Serif CJK fallback).
        if (best->isLargeTtc && !isCjkLang && !isCanonicalCjkFamily(fam0Lower)) {
            FcFontSet *emptyOut = g_api.setCreate();
            if (result) {
                *result = kFcResultNoMatch;
            }
            return emptyOut;
        }

        FcFontSet *out = g_api.setCreate();
        if (out) {
            FcPattern *dup = g_api.patDup(best->pat);
            if (dup) {
                g_api.setAdd(out, dup);
                if (result) {
                    *result = kFcResultMatch;
                }
                return out;
            }
            g_api.setDestroy(out);
        }
    }

    // 2. Unknown family name: fallback depends solely on (weight, slant, spacing, lang).
    const std::string fbKey = std::to_string(wantWeight) + "|"
                              + std::to_string(wantSlant) + "|"
                              + std::to_string(wantSpacing) + "|"
                              + langKey;
    {
        std::lock_guard<std::mutex> lk(g_fallbackMu);
        auto it = g_fallbackCache.find(fbKey);
        if (it != g_fallbackCache.end()) {
            FcFontSet *out = g_api.setCreate();
            if (out) {
                for (FcPattern *fp : it->second) {
                    FcPattern *dup = g_api.patDup(fp);
                    if (dup) {
                        g_api.setAdd(out, dup);
                    }
                }
                if (result) {
                    *result = kFcResultMatch;
                }
                return out;
            }
        }
    }

    FcFontSet *full = g_api.sort(config, p, trim, csp, result);
    if (full && full->nfont > 0) {
        std::vector<FcPattern *> top;
        top.reserve(4);
        for (int i = 0; i < full->nfont && top.size() < 4; ++i) {
            FcChar8 *file = nullptr;
            if (g_api.getStr(full->fonts[i], "file", 0, &file) == kFcResultMatch
                && file
                && hasSupportedPdfFontExt(reinterpret_cast<const char *>(file), nullptr)) {
                FcPattern *dup = g_api.patDup(full->fonts[i]);
                if (dup) {
                    top.push_back(dup);
                }
            }
        }
        if (!top.empty()) {
            std::lock_guard<std::mutex> lk(g_fallbackMu);
            g_fallbackCache.emplace(fbKey, std::move(top));
        }
    }
    return full;
}
