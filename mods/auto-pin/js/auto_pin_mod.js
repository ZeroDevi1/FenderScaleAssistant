(function () {
    SomfRuntime.registerMod({
        id: "auto-pin",
        defaultState: {
            autoPinMode: 0
        },

        onLoadState: function (kv, svc) {
            if (kv.auto_pin_mode !== undefined) {
                svc.state.autoPinMode = SomfRuntime.clampInt(kv.auto_pin_mode, 0, 2, 0);
            }
        },

        onSerializeState: function (svc) {
            return {
                auto_pin_mode: svc.state.autoPinMode
            };
        },

        onInit: function (svc) {
            var pMode = svc.paramList.addInteger(0, 2, "autoPinMode");
            pMode.default = 0;
            pMode.value = SomfRuntime.clampInt(svc.state.autoPinMode, 0, 2, 0);
            svc.modStore.autoPinModeParam = pMode;

            svc.bindParam("autoPinMode", function (param) {
                svc.state.autoPinMode = SomfRuntime.clampInt(param.value, 0, 2, 0);
                svc.persistState(true);
                SomfRuntime.log((SomfRuntime.isZh() ? "插件默认独立窗口模式: " : "Auto-Pin Mode: ") + svc.state.autoPinMode);
            });
        },

        onSyncParams: function (svc) {
            if (svc.modStore.autoPinModeParam) {
                svc.modStore.autoPinModeParam.value = SomfRuntime.clampInt(svc.state.autoPinMode, 0, 2, 0);
            }
        }
    });
})();
