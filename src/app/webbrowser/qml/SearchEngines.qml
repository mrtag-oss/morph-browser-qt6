/*
 * Copyright 2015 Canonical Ltd.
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

import QtQuick
import webbrowserapp.private 0.1

Item {
    id: searchEngines

    property var searchPaths: []
    readonly property string customSearchPath: (searchPaths && searchPaths.length > 0) ? searchPaths[0] : ""
    readonly property var engines: ListModel {}
    property int revision: 0

    signal catalogUpdated()

    onSearchPathsChanged: delayedPopulation.restart()

    function refresh() {
        delayedPopulation.stop()
        internal.populateModel()
    }

    SearchEngine {
        id: catalogWatcher
        searchPaths: searchEngines.searchPaths
        onCatalogChanged: delayedPopulation.restart()
    }

    QtObject {
        id: internal

        function populateModel() {
            var filenames = catalogWatcher.listEngineFilenames()
            var nextEntries = []
            for (var i = 0; i < filenames.length; ++i) {
                var fname = filenames[i]
                var engine = searchEngineComponent.createObject(null, {filename: fname})
                try {
                    if (engine && engine.valid) {
                        nextEntries.push({
                            "filename": fname,
                            "name": engine.name,
                            "description": engine.description,
                            "urlTemplate": engine.urlTemplate,
                            "suggestionsUrlTemplate": engine.suggestionsUrlTemplate,
                            "userDefined": engine.userDefined,
                            "builtIn": engine.builtIn
                        })
                    }
                } finally {
                    if (engine) {
                        engine.destroy()
                    }
                }
            }
            var sameOrder = (engines.count === nextEntries.length)
            if (sameOrder) {
                for (var k = 0; k < nextEntries.length; ++k) {
                    if (engines.get(k).filename !== nextEntries[k].filename) {
                        sameOrder = false
                        break
                    }
                }
            }
            if (sameOrder) {
                for (var j = 0; j < nextEntries.length; ++j) {
                    engines.set(j, nextEntries[j])
                }
            } else {
                engines.clear()
                for (var m = 0; m < nextEntries.length; ++m) {
                    engines.append(nextEntries[m])
                }
            }
            searchEngines.revision += 1
            searchEngines.catalogUpdated()
        }
    }

    Timer {
        id: delayedPopulation
        interval: 25
        onTriggered: internal.populateModel()
    }

    Component {
        id: searchEngineComponent

        SearchEngine {
            searchPaths: searchEngines.searchPaths
        }
    }
}
