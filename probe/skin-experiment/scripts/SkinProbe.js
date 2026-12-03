"use strict";

function describeTheme(themes, id) {
    try {
        var theme = themes.getTheme(id);
        if (!theme) return { found: false };
        return {
            found: true,
            getImage: typeof theme.getImage === "function",
            getStyle: typeof theme.getStyle === "function",
            whiteKeysVertical: typeof theme.getImage === "function" && !!theme.getImage("Shared/WhiteKeysVertical")
        };
    } catch (error) {
        return { status: "lookup-error" };
    }
}

function recordSkinProbe(report) {
    var stamp = new Date().toISOString().replace(/[^0-9TZ]/g, "-");
    var url = Host.Url("local://$USERCONTENT/FenderScaleSkinProbe-" + stamp + ".json");
    url.makeUnique();
    var stream = Host.IO.createTextFile(url);
    if (!stream) return;
    try {
        stream.writeLine(JSON.stringify(report));
    } finally {
        stream.close();
    }
}

function createFenderScaleSkinProbe() {
    var packageId = "fenderscaleassistant.skinprobe";
    var retainedId = packageId + ".retained";
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            var themes = Host.GUI.Themes;
            // Explicitly retain this copy in the CCL ThemeManager for the document rebuild.
            var theme = themes.getTheme(retainedId) ||
                themes.loadTheme(Host.Url("package://" + packageId + "/skin/", true), retainedId);
            var editor = Host.Objects.getObjectByUrl(
                "object://studioapp/DocumentManager/ActiveDocument/Editor/MusicEditor");
            recordSkinProbe({
                packageTheme: describeTheme(themes, packageId),
                retainedTheme: describeTheme(themes, retainedId),
                appAliases: {
                    hostapp: describeTheme(themes, "hostapp"),
                    studioapp: describeTheme(themes, "studioapp"),
                    cclgui: describeTheme(themes, "cclgui")
                },
                viewFactoryInterface: "IViewFactory" in Host.Interfaces,
                editorChildren: editor && typeof editor.find === "function" ? {
                    verticalScale: !!editor.find("VerticalScale"),
                    timeLineView: !!editor.find("TimeLineView")
                } : null
            });
            if (!theme) {
                Host.Console.writeLine("Fender Scale Skin Probe: retained theme did not load.");
                return Host.Results.kResultFailed;
            }
            Host.GUI.runDialog(theme, "FsaSkinParseCheck", this);
            Host.GUI.runDialog(theme, "FsaSkinSelfCheck", this);
            return Host.Results.kResultOk;
        }
    };
}
