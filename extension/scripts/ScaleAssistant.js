include_file("resource://{main}/sdk/cclapp.js");

var kPackageId = "fenderscaleassistant.scaleassistant";
var kRetainedThemeId = kPackageId + ".retained";
var kObjectName = "FenderScaleAssistant";
var kStateFileUrl = "local://$APPSETTINGS/FenderScaleAssistant.state";
var kCurrentStateSchema = 2;

var g_serviceInstance = null;

function logConsole(message) {
    try {
        if (Host && Host.Console) {
            Host.Console.writeLine("[FenderScaleAssistant] " + message);
        }
    } catch (e) {
    }
}

function defaultState() {
    return {
        schema: kCurrentStateSchema,
        followScale: false,
        rootMark: true,
        lightRoll: false,
        seq: 0
    };
}

function readState() {
    var state = defaultState();
    var fileSchema = 1;
    var fileExisted = false;
    try {
        var url = Host.Url(kStateFileUrl);
        if (!Host.IO.File(url).exists()) {
            return { state: state, needsMigration: true };
        }
        fileExisted = true;
        var reader = Host.IO.openTextFile(url);
        if (!reader) {
            return { state: state, needsMigration: false };
        }
        try {
            while (!reader.endOfStream) {
                var line = reader.readLine();
                if (!line) continue;
                var idx = line.indexOf("=");
                if (idx < 0) continue;
                var key = line.slice(0, idx).replace(/^\uFEFF/, "").trim();
                var val = line.slice(idx + 1).trim();
                if (key === "schema") {
                    var parsedSchema = parseInt(val, 10);
                    if (!isNaN(parsedSchema)) {
                        fileSchema = parsedSchema;
                    }
                } else if (key === "followScale") {
                    state.followScale = (val !== "0" && val !== "false");
                } else if (key === "rootMark") {
                    state.rootMark = (val !== "0" && val !== "false");
                } else if (key === "lightRoll") {
                    state.lightRoll = (val !== "0" && val !== "false");
                } else if (key === "seq") {
                    var parsedSeq = parseInt(val, 10);
                    if (!isNaN(parsedSeq)) {
                        state.seq = parsedSeq;
                    }
                }
            }
        } finally {
            reader.close();
        }
    } catch (e) {
        logConsole("readState failed: " + e);
    }

    // 迁移旧版默认开启的状态文件：改为默认关闭，由用户按需打开开关
    if (!fileExisted || fileSchema < kCurrentStateSchema) {
        state.schema = kCurrentStateSchema;
        state.followScale = false;
        state.lightRoll = false;
        return { state: state, needsMigration: true };
    }

    state.schema = fileSchema;
    return { state: state, needsMigration: false };
}

function writeState(state) {
    state.schema = kCurrentStateSchema;
    state.seq = (state.seq || 0) + 1;
    try {
        var url = Host.Url(kStateFileUrl);
        var writer = Host.IO.createTextFile(url);
        if (!writer) {
            logConsole("writeState could not open " + kStateFileUrl);
            return false;
        }
        try {
            writer.writeLine("schema=" + kCurrentStateSchema);
            writer.writeLine("followScale=" + (state.followScale ? "1" : "0"));
            writer.writeLine("rootMark=" + (state.rootMark ? "1" : "0"));
            writer.writeLine("lightRoll=" + (state.lightRoll ? "1" : "0"));
            writer.writeLine("seq=" + state.seq);
        } finally {
            writer.close();
        }
        return true;
    } catch (e) {
        logConsole("writeState failed: " + e);
        return false;
    }
}

function ensureOverlayThemeLoaded() {
    try {
        var themes = Host.GUI && Host.GUI.Themes;
        if (!themes) return;
        if (!themes.getTheme(kRetainedThemeId)) {
            themes.loadTheme(Host.Url("package://" + kPackageId + "/skin/", true), kRetainedThemeId);
        }
    } catch (e) {
        logConsole("loadTheme failed: " + e);
    }
}

function getLiveService() {
    if (g_serviceInstance) {
        return g_serviceInstance;
    }
    try {
        if (Host && Host.Objects) {
            return Host.Objects.getObjectByUrl(kObjectName);
        }
    } catch (e) {
    }
    return null;
}

function ScaleAssistantService() {
    this.isSyncingParams = false;
    this.followScaleParam = null;
    this.rootMarkParam = null;
    this.lightRollParam = null;
}

ScaleAssistantService.prototype = new CCL.JS.Component();

ScaleAssistantService.prototype.syncParamsFromState = function (state) {
    if (!this.paramList) return;
    this.isSyncingParams = true;
    try {
        if (this.followScaleParam) {
            this.followScaleParam.value = !!state.followScale;
        }
        if (this.rootMarkParam) {
            this.rootMarkParam.value = !!state.rootMark;
        }
        if (this.lightRollParam) {
            this.lightRollParam.value = !!state.lightRoll;
        }
    } finally {
        this.isSyncingParams = false;
    }
};

ScaleAssistantService.prototype.initialize = function (context) {
    CCL.JS.Component.prototype.initialize.call(this, context);

    var loaded = readState();
    var state = loaded.state;
    if (loaded.needsMigration) {
        writeState(state);
    }

    this.isSyncingParams = true;
    try {
        this.followScaleParam = this.paramList.addParam("followScale");
        this.followScaleParam.default = false;
        this.followScaleParam.value = !!state.followScale;

        this.rootMarkParam = this.paramList.addParam("rootMark");
        this.rootMarkParam.default = true;
        this.rootMarkParam.value = !!state.rootMark;

        this.lightRollParam = this.paramList.addParam("lightRoll");
        this.lightRollParam.default = false;
        this.lightRollParam.value = !!state.lightRoll;
    } finally {
        this.isSyncingParams = false;
    }

    g_serviceInstance = this;
    try {
        Host.Objects.registerObject(this, kObjectName);
    } catch (e) {
        logConsole("registerObject failed: " + e);
    }

    ensureOverlayThemeLoaded();
    return Host.Results.kResultOk;
};

ScaleAssistantService.prototype.terminate = function () {
    if (g_serviceInstance === this) {
        g_serviceInstance = null;
    }
    try {
        Host.Objects.unregisterObject(this);
    } catch (e) {
    }
    this.followScaleParam = null;
    this.rootMarkParam = null;
    this.lightRollParam = null;
    return CCL.JS.Component.prototype.terminate.call(this);
};

ScaleAssistantService.prototype.paramChanged = function (param) {
    if (this.isSyncingParams || !param) {
        return;
    }
    var state = readState().state;
    if (param.name === "followScale") {
        state.followScale = !!param.value;
    } else if (param.name === "rootMark") {
        state.rootMark = !!param.value;
    } else if (param.name === "lightRoll") {
        state.lightRoll = !!param.value;
    } else {
        return;
    }
    writeState(state);
    logConsole("State: followScale=" + (state.followScale ? "ON" : "OFF") +
        " rootMark=" + (state.rootMark ? "ON" : "OFF") +
        " lightRoll=" + (state.lightRoll ? "ON" : "OFF"));
};

function createScaleAssistantService() {
    return new ScaleAssistantService();
}

function toggleBooleanField(fieldName, label) {
    ensureOverlayThemeLoaded();
    var state = readState().state;
    state[fieldName] = !state[fieldName];
    writeState(state);

    var svc = getLiveService();
    if (svc && svc.syncParamsFromState) {
        svc.syncParamsFromState(state);
    }

    logConsole(label + ": " + (state[fieldName] ? "ON" : "OFF") +
        " (Guide=" + (state.followScale ? "ON" : "OFF") +
        ", Root=" + (state.rootMark ? "ON" : "OFF") +
        ", Light=" + (state.lightRoll ? "ON" : "OFF") + ")");
}

function createToggleScaleGuideTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () {
            return Host.Results.kResultOk;
        },
        performEdit: function () {
            toggleBooleanField("followScale", "Scale Guide");
            return Host.Results.kResultOk;
        }
    };
}

function createToggleRootMarkTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () {
            return Host.Results.kResultOk;
        },
        performEdit: function () {
            toggleBooleanField("rootMark", "Root Mark");
            return Host.Results.kResultOk;
        }
    };
}

function createToggleLightRollTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () {
            return Host.Results.kResultOk;
        },
        performEdit: function () {
            toggleBooleanField("lightRoll", "Light Piano Roll");
            return Host.Results.kResultOk;
        }
    };
}

function createRefreshScaleGuideTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () {
            return Host.Results.kResultOk;
        },
        performEdit: function () {
            ensureOverlayThemeLoaded();
            var state = readState().state;
            writeState(state);
            var svc = getLiveService();
            if (svc && svc.syncParamsFromState) {
                svc.syncParamsFromState(state);
            }
            logConsole("Refreshed Scale Guide view.");
            return Host.Results.kResultOk;
        }
    };
}
