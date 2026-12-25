/*
 * Crisp monochrome SVG icon set for pure Qt 6 Fusion Morph Browser UI.
 * Covers all 64+ icon names used across browser chrome, tabs, settings, dialogs, and menus
 * without depending on the legacy Suru icon theme.
 */
#pragma once

#include <QHash>
#include <QString>

inline const QHash<QString, QString> &morphBuiltinSvgIcons()
{
    static const QHash<QString, QString> kIcons = {
        // Navigation
        {QStringLiteral("back"), QStringLiteral("<path d='M15 18l-6-6 6-6'/>")},
        {QStringLiteral("previous"), QStringLiteral("<path d='M15 18l-6-6 6-6'/>")},
        {QStringLiteral("go-previous"), QStringLiteral("<path d='M15 18l-6-6 6-6'/>")},
        {QStringLiteral("next"), QStringLiteral("<path d='M9 6l6 6-6 6'/>")},
        {QStringLiteral("go-next"), QStringLiteral("<path d='M9 6l6 6-6 6'/>")},
        {QStringLiteral("up"), QStringLiteral("<path d='M18 15l-6-6-6 6'/>")},
        {QStringLiteral("down"), QStringLiteral("<path d='M6 9l6 6 6-6'/>")},
        {QStringLiteral("collapsed"), QStringLiteral("<path d='M9 6l6 6-6 6'/>")},
        {QStringLiteral("expanded"), QStringLiteral("<path d='M6 9l6 6 6-6'/>")},
        {QStringLiteral("reload"), QStringLiteral("<path d='M21 12a9 9 0 1 1-2.64-6.36'/><polyline points='21 3 21 9 15 9'/>")},
        {QStringLiteral("reset"), QStringLiteral("<path d='M3 12a9 9 0 1 0 3-6.7L3 8'/><polyline points='3 3 3 8 8 8'/>")},
        {QStringLiteral("stop"), QStringLiteral("<line x1='6' y1='6' x2='18' y2='18'/><line x1='18' y1='6' x2='6' y2='18'/>")},
        {QStringLiteral("close"), QStringLiteral("<line x1='6' y1='6' x2='18' y2='18'/><line x1='18' y1='6' x2='6' y2='18'/>")},
        {QStringLiteral("cancel"), QStringLiteral("<circle cx='12' cy='12' r='9'/><line x1='9' y1='9' x2='15' y2='15'/><line x1='15' y1='9' x2='9' y2='15'/>")},
        {QStringLiteral("add"), QStringLiteral("<line x1='12' y1='5' x2='12' y2='19'/><line x1='5' y1='12' x2='19' y2='12'/>")},
        {QStringLiteral("list-remove"), QStringLiteral("<line x1='5' y1='12' x2='19' y2='12'/>")},
        {QStringLiteral("delete"), QStringLiteral("<polyline points='3 6 5 6 21 6'/><path d='M19 6l-1 14a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2L5 6'/><path d='M10 11v6'/><path d='M14 11v6'/><path d='M9 6V4a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v2'/>")},
        {QStringLiteral("ok"), QStringLiteral("<polyline points='20 6 9 17 4 12'/>")},
        {QStringLiteral("tick"), QStringLiteral("<polyline points='20 6 9 17 4 12'/>")},
        {QStringLiteral("finish"), QStringLiteral("<polyline points='20 6 9 17 4 12'/>")},
        {QStringLiteral("select"), QStringLiteral("<rect x='3' y='5' width='18' height='14' rx='2'/><polyline points='8 12 11 15 16 9'/>")},
        {QStringLiteral("selectall"), QStringLiteral("<rect x='3' y='3' width='18' height='18' rx='2'/><polyline points='8 12 11 15 16 9'/>")},
        {QStringLiteral("edit-select-all"), QStringLiteral("<rect x='3' y='3' width='18' height='18' rx='2'/><polyline points='8 12 11 15 16 9'/>")},

        // Menus, tabs, search, settings
        {QStringLiteral("contextual-menu"), QStringLiteral("<circle cx='12' cy='5' r='1.6' fill='currentColor' stroke='none'/><circle cx='12' cy='12' r='1.6' fill='currentColor' stroke='none'/><circle cx='12' cy='19' r='1.6' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("dropdown-menu"), QStringLiteral("<path d='M6 9l6 6 6-6'/>")},
        {QStringLiteral("browser-tabs"), QStringLiteral("<rect x='4' y='6' width='13' height='13' rx='2'/><path d='M8 3h10a2 2 0 0 1 2 2v10'/>")},
        {QStringLiteral("view-grid-symbolic"), QStringLiteral("<rect x='3' y='3' width='7' height='7' rx='1'/><rect x='14' y='3' width='7' height='7' rx='1'/><rect x='3' y='14' width='7' height='7' rx='1'/><rect x='14' y='14' width='7' height='7' rx='1'/>")},
        {QStringLiteral("search"), QStringLiteral("<circle cx='11' cy='11' r='7'/><line x1='21' y1='21' x2='16.65' y2='16.65'/>")},
        {QStringLiteral("websearch"), QStringLiteral("<circle cx='11' cy='11' r='7'/><line x1='21' y1='21' x2='16.65' y2='16.65'/>")},
        {QStringLiteral("find"), QStringLiteral("<circle cx='11' cy='11' r='7'/><line x1='21' y1='21' x2='16.65' y2='16.65'/>")},
        {QStringLiteral("settings"), QStringLiteral("<circle cx='12' cy='12' r='3'/><path d='M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06A1.65 1.65 0 0 0 4.68 15a1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06A1.65 1.65 0 0 0 9 4.68a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06A1.65 1.65 0 0 0 19.4 9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z'/>")},

        // Bookmarks, history, downloads, privacy, security
        {QStringLiteral("bookmark"), QStringLiteral("<path d='M19 21l-7-5-7 5V5a2 2 0 0 1 2-2h10a2 2 0 0 1 2 2z'/>")},
        {QStringLiteral("starred"), QStringLiteral("<polygon points='12 2 15.09 8.26 22 9.27 17 14.14 18.18 21.02 12 17.77 5.82 21.02 7 14.14 2 9.27 8.91 8.26 12 2' fill='currentColor'/>")},
        {QStringLiteral("non-starred"), QStringLiteral("<polygon points='12 2 15.09 8.26 22 9.27 17 14.14 18.18 21.02 12 17.77 5.82 21.02 7 14.14 2 9.27 8.91 8.26 12 2'/>")},
        {QStringLiteral("history"), QStringLiteral("<circle cx='12' cy='12' r='9'/><polyline points='12 7 12 12 15.5 14'/>")},
        {QStringLiteral("download"), QStringLiteral("<path d='M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4'/><polyline points='7 10 12 15 17 10'/><line x1='12' y1='15' x2='12' y2='3'/>")},
        {QStringLiteral("save"), QStringLiteral("<path d='M19 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11l5 5v11a2 2 0 0 1-2 2z'/><polyline points='17 21 17 13 7 13 7 21'/><polyline points='7 3 7 8 15 8'/>")},
        {QStringLiteral("save-as"), QStringLiteral("<path d='M19 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11l5 5v11a2 2 0 0 1-2 2z'/><polyline points='17 21 17 13 7 13 7 21'/><polyline points='7 3 7 8 15 8'/>")},
        {QStringLiteral("save-to"), QStringLiteral("<path d='M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4'/><polyline points='7 10 12 15 17 10'/><line x1='12' y1='15' x2='12' y2='3'/>")},
        {QStringLiteral("installing"), QStringLiteral("<path d='M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4'/><polyline points='7 10 12 15 17 10'/><line x1='12' y1='15' x2='12' y2='3'/>")},
        {QStringLiteral("private-browsing"), QStringLiteral("<path d='M2 12h20'/><path d='M5 12l2-6h10l2 6'/><circle cx='8.5' cy='16.5' r='2.5'/><circle cx='15.5' cy='16.5' r='2.5'/><path d='M11 16.5h2'/>")},
        {QStringLiteral("network-secure"), QStringLiteral("<rect x='5' y='11' width='14' height='10' rx='2'/><path d='M8 11V7a4 4 0 0 1 8 0v4'/>")},
        {QStringLiteral("lock"), QStringLiteral("<rect x='5' y='11' width='14' height='10' rx='2'/><path d='M8 11V7a4 4 0 0 1 8 0v4'/>")},
        {QStringLiteral("key"), QStringLiteral("<circle cx='8' cy='15' r='4'/><path d='M11 12l9-9'/><path d='M16 7l3 3'/><path d='M18.5 4.5l2.5 2.5'/>")},
        {QStringLiteral("security-alert"), QStringLiteral("<path d='M12 2l8 4v6c0 5-3.5 8.5-8 10-4.5-1.5-8-5-8-10V6l8-4z'/><line x1='12' y1='8' x2='12' y2='13'/><circle cx='12' cy='16.5' r='0.9' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("dialog-warning-symbolic"), QStringLiteral("<path d='M10.29 3.86L1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z'/><line x1='12' y1='9' x2='12' y2='13'/><circle cx='12' cy='17' r='0.9' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("dialog-question-symbolic"), QStringLiteral("<circle cx='12' cy='12' r='9'/><path d='M9.5 9a2.5 2.5 0 0 1 5 0c0 1.8-2.5 2.2-2.5 4'/><circle cx='12' cy='16.8' r='0.9' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("error"), QStringLiteral("<circle cx='12' cy='12' r='9'/><line x1='12' y1='8' x2='12' y2='13'/><circle cx='12' cy='16.5' r='0.9' fill='currentColor' stroke='none'/>")},

        // Edit / clipboard / zoom / print / share / web
        {QStringLiteral("edit"), QStringLiteral("<path d='M11 4H4a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7'/><path d='M18.5 2.5a2.12 2.12 0 0 1 3 3L12 15l-4 1 1-4 9.5-9.5z'/>")},
        {QStringLiteral("copy"), QStringLiteral("<rect x='9' y='9' width='13' height='13' rx='2'/><path d='M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1'/>")},
        {QStringLiteral("edit-copy"), QStringLiteral("<rect x='9' y='9' width='13' height='13' rx='2'/><path d='M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1'/>")},
        {QStringLiteral("cut"), QStringLiteral("<circle cx='6' cy='6' r='3'/><circle cx='6' cy='18' r='3'/><line x1='20' y1='4' x2='8.12' y2='15.88'/><line x1='14.47' y1='14.48' x2='20' y2='20'/><line x1='8.12' y1='8.12' x2='12' y2='12'/>")},
        {QStringLiteral("edit-cut"), QStringLiteral("<circle cx='6' cy='6' r='3'/><circle cx='6' cy='18' r='3'/><line x1='20' y1='4' x2='8.12' y2='15.88'/><line x1='14.47' y1='14.48' x2='20' y2='20'/><line x1='8.12' y1='8.12' x2='12' y2='12'/>")},
        {QStringLiteral("paste"), QStringLiteral("<path d='M16 4h2a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2h2'/><rect x='8' y='2' width='8' height='4' rx='1'/>")},
        {QStringLiteral("edit-paste"), QStringLiteral("<path d='M16 4h2a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2h2'/><rect x='8' y='2' width='8' height='4' rx='1'/>")},
        {QStringLiteral("undo"), QStringLiteral("<polyline points='9 14 4 9 9 4'/><path d='M20 20v-7a4 4 0 0 0-4-4H4'/>")},
        {QStringLiteral("edit-undo"), QStringLiteral("<polyline points='9 14 4 9 9 4'/><path d='M20 20v-7a4 4 0 0 0-4-4H4'/>")},
        {QStringLiteral("redo"), QStringLiteral("<polyline points='15 14 20 9 15 4'/><path d='M4 20v-7a4 4 0 0 1 4-4h12'/>")},
        {QStringLiteral("edit-redo"), QStringLiteral("<polyline points='15 14 20 9 15 4'/><path d='M4 20v-7a4 4 0 0 1 4-4h12'/>")},
        {QStringLiteral("zoom-in"), QStringLiteral("<circle cx='11' cy='11' r='7'/><line x1='21' y1='21' x2='16.65' y2='16.65'/><line x1='11' y1='8' x2='11' y2='14'/><line x1='8' y1='11' x2='14' y2='11'/>")},
        {QStringLiteral("zoom-out"), QStringLiteral("<circle cx='11' cy='11' r='7'/><line x1='21' y1='21' x2='16.65' y2='16.65'/><line x1='8' y1='11' x2='14' y2='11'/>")},
        {QStringLiteral("document-print"), QStringLiteral("<polyline points='6 9 6 2 18 2 18 9'/><path d='M6 18H4a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2h16a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2h-2'/><rect x='6' y='14' width='12' height='8'/>")},
        {QStringLiteral("document-open"), QStringLiteral("<path d='M22 19a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h5l2 3h9a2 2 0 0 1 2 2z'/>")},
        {QStringLiteral("share"), QStringLiteral("<circle cx='18' cy='5' r='3'/><circle cx='6' cy='12' r='3'/><circle cx='18' cy='19' r='3'/><line x1='8.59' y1='13.51' x2='15.42' y2='17.49'/><line x1='15.41' y1='6.51' x2='8.59' y2='10.49'/>")},
        {QStringLiteral("external-link"), QStringLiteral("<path d='M18 13v6a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h6'/><polyline points='15 3 21 3 21 9'/><line x1='10' y1='14' x2='21' y2='3'/>")},
        {QStringLiteral("stock_website"), QStringLiteral("<circle cx='12' cy='12' r='9'/><line x1='3' y1='12' x2='21' y2='12'/><path d='M12 3a14 14 0 0 1 0 18 14 14 0 0 1 0-18z'/>")},
        {QStringLiteral("stock_ebook"), QStringLiteral("<path d='M4 19.5A2.5 2.5 0 0 1 6.5 17H20'/><path d='M6.5 2H20v20H6.5A2.5 2.5 0 0 1 4 19.5v-15A2.5 2.5 0 0 1 6.5 2z'/>")},
        {QStringLiteral("text-xml-symbolic"), QStringLiteral("<polyline points='16 18 22 12 16 6'/><polyline points='8 6 2 12 8 18'/>")},
        {QStringLiteral("contact"), QStringLiteral("<path d='M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2'/><circle cx='12' cy='7' r='4'/>")},
        {QStringLiteral("shown"), QStringLiteral("<path d='M1 12s4-7 11-7 11 7 11 7-4 7-11 7-11-7-11-7z'/><circle cx='12' cy='12' r='3'/>")},
        {QStringLiteral("view-on"), QStringLiteral("<path d='M1 12s4-7 11-7 11 7 11 7-4 7-11 7-11-7-11-7z'/><circle cx='12' cy='12' r='3'/>")},
        {QStringLiteral("hidden"), QStringLiteral("<path d='M17.94 17.94A10.94 10.94 0 0 1 12 19c-7 0-11-7-11-7a21.77 21.77 0 0 1 5.06-5.94'/><path d='M9.9 4.24A10.94 10.94 0 0 1 12 5c7 0 11 7 11 7a21.77 21.77 0 0 1-2.16 3.19'/><line x1='1' y1='1' x2='23' y2='23'/>")},
        {QStringLiteral("view-off"), QStringLiteral("<path d='M17.94 17.94A10.94 10.94 0 0 1 12 19c-7 0-11-7-11-7a21.77 21.77 0 0 1 5.06-5.94'/><path d='M9.9 4.24A10.94 10.94 0 0 1 12 5c7 0 11 7 11 7a21.77 21.77 0 0 1-2.16 3.19'/><line x1='1' y1='1' x2='23' y2='23'/>")},
        {QStringLiteral("computer"), QStringLiteral("<rect x='2' y='3' width='20' height='14' rx='2'/><line x1='8' y1='21' x2='16' y2='21'/><line x1='12' y1='17' x2='12' y2='21'/>")},
        {QStringLiteral("tablet"), QStringLiteral("<rect x='3' y='4' width='18' height='16' rx='2'/><line x1='18' y1='12' x2='18.01' y2='12'/>")},
        {QStringLiteral("smartphone"), QStringLiteral("<rect x='5' y='2' width='14' height='20' rx='2'/><line x1='12' y1='18' x2='12.01' y2='18'/>")},
        {QStringLiteral("phone"), QStringLiteral("<rect x='5' y='2' width='14' height='20' rx='2'/><line x1='12' y1='18' x2='12.01' y2='18'/>")},
        {QStringLiteral("folder"), QStringLiteral("<path d='M22 19a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h5l2 3h9a2 2 0 0 1 2 2z'/>")},
        {QStringLiteral("file"), QStringLiteral("<path d='M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z'/><polyline points='14 2 14 8 20 8'/>")},
        {QStringLiteral("info"), QStringLiteral("<circle cx='12' cy='12' r='9'/><line x1='12' y1='16' x2='12' y2='12'/><circle cx='12' cy='8.5' r='0.9' fill='currentColor' stroke='none'/>")},

        // Media playback / downloads / misc icons
        {QStringLiteral("media-preview-pause"), QStringLiteral("<rect x='6' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/><rect x='14' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("media-playback-pause"), QStringLiteral("<rect x='6' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/><rect x='14' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("pause"), QStringLiteral("<rect x='6' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/><rect x='14' y='5' width='4' height='14' rx='1' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("media-preview-start"), QStringLiteral("<polygon points='7 5 19 12 7 19' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("media-playback-start"), QStringLiteral("<polygon points='7 5 19 12 7 19' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("play"), QStringLiteral("<polygon points='7 5 19 12 7 19' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("clock"), QStringLiteral("<circle cx='12' cy='12' r='9'/><polyline points='12 7 12 12 15.5 14'/>")},
        {QStringLiteral("go-down"), QStringLiteral("<line x1='12' y1='5' x2='12' y2='19'/><polyline points='18 13 12 19 6 13'/>")},
        {QStringLiteral("private-tab-new"), QStringLiteral("<path d='M2 12h20'/><path d='M5 12l2-6h10l2 6'/><circle cx='8.5' cy='16.5' r='2.5'/><circle cx='15.5' cy='16.5' r='2.5'/><path d='M11 16.5h2'/>")},
        {QStringLiteral("stock_application"), QStringLiteral("<rect x='3' y='4' width='18' height='16' rx='2'/><line x1='3' y1='9' x2='21' y2='9'/>")},
        {QStringLiteral("stock_image"), QStringLiteral("<rect x='3' y='4' width='18' height='16' rx='2'/><circle cx='8.5' cy='9.5' r='1.5'/><polyline points='21 16 16 11 5 20'/>")},
        {QStringLiteral("dragging"), QStringLiteral("<polyline points='5 9 2 12 5 15'/><polyline points='9 5 12 2 15 5'/><polyline points='15 19 12 22 9 19'/><polyline points='19 9 22 12 19 15'/><line x1='2' y1='12' x2='22' y2='12'/><line x1='12' y1='2' x2='12' y2='22'/>")},

        // MIME / file category icons for downloads
        {QStringLiteral("package-x-generic"), QStringLiteral("<path d='M21 8a2 2 0 0 0-1-1.73l-7-4a2 2 0 0 0-2 0l-7 4A2 2 0 0 0 3 8v8a2 2 0 0 0 1 1.73l7 4a2 2 0 0 0 2 0l7-4A2 2 0 0 0 21 16Z'/><polyline points='3.29 7 12 12 20.71 7'/><line x1='12' y1='22' x2='12' y2='12'/>")},
        {QStringLiteral("application-pdf"), QStringLiteral("<path d='M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z'/><polyline points='14 2 14 8 20 8'/><line x1='8' y1='13' x2='16' y2='13'/><line x1='8' y1='17' x2='13' y2='17'/>")},
        {QStringLiteral("text-x-generic"), QStringLiteral("<path d='M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z'/><polyline points='14 2 14 8 20 8'/><line x1='8' y1='13' x2='16' y2='13'/><line x1='8' y1='17' x2='16' y2='17'/>")},
        {QStringLiteral("image-x-generic"), QStringLiteral("<rect x='3' y='4' width='18' height='16' rx='2'/><circle cx='8.5' cy='9.5' r='1.5'/><polyline points='21 16 16 11 5 20'/>")},
        {QStringLiteral("video-x-generic"), QStringLiteral("<rect x='2' y='4' width='20' height='16' rx='2'/><polygon points='10 8.5 16 12 10 15.5' fill='currentColor' stroke='none'/>")},
        {QStringLiteral("audio-x-generic"), QStringLiteral("<path d='M9 18V5l12-2v13'/><circle cx='6' cy='18' r='3'/><circle cx='18' cy='16' r='3'/>")},
    };
    return kIcons;
}
