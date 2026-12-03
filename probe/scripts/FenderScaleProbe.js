"use strict";

var scaleCandidates = [
    "scale", "scaleRoot", "scaleType", "scaleMask", "musicalScale", "trackScale",
    "scaleEditor", "scalePanel", "scaleController", "showScaleDegrees", "pitchVisibility",
    "snapToScale", "scaleSnap", "showScale", "showScaleGuides", "noteColoringScheme",
    "whiteKeyColor", "blackKeyColor", "rootNote", "snap", "MusicalScale"
];
var viewCandidates = [
    "noteEditor", "musicEditor", "keyboardView", "pitchView", "pianoKeyboard", "controller",
    "view", "parameters", "parameterList", "findParameter", "invalidate", "redraw",
    "MusicPitchScaleManager", "PitchScale", "MusicScalePanelContent", "VerticalScale", "TimeLineView"
];
var windowCandidates = ["activeWindow", "getActiveWindow", "getApplicationWindow"];
var editorUrl = "object://studioapp/DocumentManager/ActiveDocument/Editor/MusicEditor";

function kind(value) {
    return value === null ? "null" : typeof value;
}

function isObject(value) {
    return value !== null && (typeof value === "object" || typeof value === "function");
}

function summarizeDescriptor(property) {
    if ("value" in property) {
        return { kind: "data", type: kind(property.value), writable: property.writable };
    }
    return { kind: "accessor", getter: !!property.get, setter: !!property.set };
}

function inspectObject(value, candidates, followChildren) {
    var result = { type: kind(value), prototypes: [], candidates: {} };
    if (!isObject(value)) return result;

    var chain = [];
    var current = value;
    while (current && chain.length < 5 && chain.indexOf(current) < 0) {
        chain.push(current);
        var entry = { depth: chain.length - 1 };
        result.prototypes.push(entry);
        try {
            var names = Object.getOwnPropertyNames(current).sort();
            entry.memberCount = names.length;
            entry.members = names.slice(0, 96).map(function (name) {
                try {
                    var own = Object.getOwnPropertyDescriptor(current, name);
                    return { name: name, descriptor: own ? summarizeDescriptor(own) : null };
                } catch (error) {
                    return { name: name, status: "descriptor-error" };
                }
            });
        } catch (error) {
            entry.status = "enumeration-error";
        }
        try {
            current = Object.getPrototypeOf(current);
        } catch (error) {
            result.prototypeEnd = "prototype-error";
            break;
        }
    }
    if (!result.prototypeEnd) result.prototypeEnd = current ? "limit-or-cycle" : "null";

    candidates.forEach(function (name) {
        var candidate = { status: "outside-reflected-surface" };
        result.candidates[name] = candidate;
        try {
            candidate.hasProperty = name in value;
            for (var depth = 0; depth < chain.length; depth++) {
                var descriptor = Object.getOwnPropertyDescriptor(chain[depth], name);
                if (!descriptor) continue;
                candidate.status = "descriptor-found";
                candidate.depth = depth;
                candidate.descriptor = summarizeDescriptor(descriptor);
                if (candidate.descriptor.kind !== "data") break;

                var item = descriptor.value;
                if (scaleCandidates.indexOf(name) >= 0 &&
                    (item === null || typeof item === "number" || typeof item === "boolean" ||
                        (typeof item === "string" && item.length <= 64))) {
                    candidate.value = item;
                } else if (followChildren && isObject(item) && typeof item !== "function") {
                    candidate.object = inspectObject(item, scaleCandidates.concat(viewCandidates), false);
                }
                break;
            }
        } catch (error) {
            candidate.status = "reflection-error";
        }
    });
    return result;
}

function capture(report, path, read, candidates, followChildren) {
    try {
        var value = read();
        report.nodes[path] = inspectObject(value, candidates || [], followChildren);
        return value;
    } catch (error) {
        report.nodes[path] = { status: "read-error" };
        return undefined;
    }
}

function captureChild(report, path, parent, read, candidates, followChildren) {
    if (isObject(parent)) return capture(report, path, read, candidates, followChildren);
    report.nodes[path] = { status: "parent-unavailable" };
    return undefined;
}

function classifyPitchClasses(scale) {
    if (!isObject(scale)) return { status: "scale-unavailable" };
    try {
        if (typeof scale.contains !== "function") return { status: "contains-unavailable" };
        var members = [];
        for (var pitchClass = 0; pitchClass < 12; pitchClass++) {
            var member = scale.contains(pitchClass);
            if (typeof member !== "boolean" && member !== 0 && member !== 1) {
                return { status: "unexpected-contains-result", pitchClass: pitchClass, type: kind(member) };
            }
            if (member) members.push(pitchClass);
        }
        return { status: "read", pitchClasses: members };
    } catch (error) {
        return { status: "contains-error" };
    }
}

function readScalar(read) {
    try {
        var value = read();
        if (typeof value === "number" || typeof value === "boolean" ||
            (typeof value === "string" && value.length <= 96)) {
            return { status: "read", value: value };
        }
        return { status: "value-unavailable", type: kind(value) };
    } catch (error) {
        return { status: "read-error" };
    }
}

function findChild(controller, name) {
    try {
        if (isObject(controller) && typeof controller.find === "function") return controller.find(name);
    } catch (error) {
        return undefined;
    }
    return undefined;
}

function readParameter(controller, name) {
    try {
        if (!isObject(controller) || typeof controller.findParameter !== "function") {
            return { status: "lookup-unavailable" };
        }
        var param = controller.findParameter(name);
        if (!isObject(param)) return { status: "parameter-unavailable", type: kind(param) };
        return {
            status: "found",
            value: readScalar(function () { return param.value; }),
            display: readScalar(function () { return param.string; })
        };
    } catch (error) {
        return { status: "lookup-error" };
    }
}

function readScaleState(controller, modelScale) {
    // Parameter paths are taken from this build's engine/editor.xml Scale Panel.
    var musicalScale = findChild(controller, "MusicalScale");
    var pitchManager = findChild(controller, "MusicPitchScaleManager");
    return {
        rootNote: readScalar(function () { return modelScale.rootNote; }),
        rootControl: readParameter(controller, "MusicalScale/rootNote"),
        rootControlOnChild: readParameter(musicalScale, "rootNote"),
        scaleControl: readParameter(controller, "MusicalScale/scale"),
        snap: readParameter(controller, "MusicalScale/snap"),
        snapOnChild: readParameter(musicalScale, "snap"),
        pitchVisibility: readParameter(controller, "MusicPitchScaleManager/pitchVisibility"),
        pitchVisibilityOnChild: readParameter(pitchManager, "pitchVisibility"),
        noteColor: readParameter(controller, "Editing.NoteColoring.noteColoringScheme"),
        noteColorInConfiguration: readScalar(function () {
            return Host.studioapp.find("Application").Configuration.getValue("Editing.NoteColoring", "noteColoringScheme");
        })
    };
}

function collectReport(context) {
    var report = { schemaVersion: 2, capturedAt: new Date().toISOString(), nodes: {} };
    var candidates = scaleCandidates.concat(viewCandidates);
    capture(report, "context", function () { return context; }, candidates);

    // Read the community-documented paths explicitly. Candidate accessors stay untouched.
    var editor = captureChild(report, "context.editor", context,
        function () { return context.editor; }, candidates, true);
    captureChild(report, "context.editor.environment", editor,
        function () { return editor.environment; }, candidates, true);
    var model = captureChild(report, "context.editor.model", editor,
        function () { return editor.model; }, candidates, true);
    captureChild(report, "context.editor.activeRegion", editor,
        function () { return editor.activeRegion; }, candidates);

    // The bundled ApplyScale and Util scripts establish both read paths and contains().
    var contextScale = captureChild(report, "context.musicalScale", context,
        function () { return context.musicalScale; }, scaleCandidates);
    var modelScale = captureChild(report, "context.editor.model.musicalScale", model,
        function () { return model.musicalScale; }, scaleCandidates);
    report.membership = {
        contextScale: classifyPitchClasses(contextScale),
        modelScale: classifyPitchClasses(modelScale)
    };

    capture(report, "Host", function () { return Host; });
    capture(report, "Host.studioapp", function () { return Host.studioapp; }, viewCandidates);
    var objects = capture(report, "Host.Objects", function () { return Host.Objects; });
    var controller = captureChild(report, editorUrl, objects,
        function () { return objects.getObjectByUrl(editorUrl); }, candidates, true);
    report.scaleState = readScaleState(controller, modelScale);
    capture(report, "Host.Classes", function () { return Host.Classes; });
    capture(report, "Host.Services", function () { return Host.Services; });
    var gui = capture(report, "Host.GUI", function () { return Host.GUI; }, windowCandidates);
    var desktop = captureChild(report, "Host.GUI.Desktop", gui,
        function () { return gui.Desktop; }, windowCandidates);
    captureChild(report, "Host.GUI.Desktop.getApplicationWindow()", desktop,
        function () { return desktop.getApplicationWindow(); }, viewCandidates, true);
    captureChild(report, "Host.GUI.Commands", gui, function () { return gui.Commands; });
    return report;
}

function writeReport(report) {
    var timestamp = report.capturedAt.replace(/[^0-9TZ]/g, "-");
    var lines = JSON.stringify(report, null, 2).split("\n");
    var url = Host.Url("local://$USERCONTENT/FenderScaleProbe-" + timestamp + ".json");
    url.makeUnique();
    var writer = Host.IO.createTextFile(url);
    if (!writer) throw new Error("Could not open report file");
    try {
        lines.forEach(function (line) { writer.writeLine(line); });
    } finally {
        writer.close();
    }
}

function createFenderScaleProbe() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function (context) {
            try {
                writeReport(collectReport(context));
                return Host.Results.kResultOk;
            } catch (error) {
                if (Host.Console) Host.Console.writeLine("FenderScaleProbe could not write its JSON report.");
                return Host.Results.kResultFailed;
            }
        }
    };
}
