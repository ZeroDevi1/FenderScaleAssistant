(function () {
    function themeLabel(theme) {
        if (SomfRuntime.isZh()) {
            if (theme === 1) return "Cubase 浅灰";
            if (theme === 2) return "护眼暖灰";
            if (theme === 3) return "高对比浅色";
            return "默认深色";
        }
        if (theme === 1) return "Cubase Light";
        if (theme === 2) return "Warm Light";
        if (theme === 3) return "Crisp Light";
        return "Dark";
    }

    SomfRuntime.registerMod({
        id: "light-piano-roll",
        defaultState: {
            pianoRollTheme: 0,
            lastLightTheme: 1
        },

        onLoadState: function (kv, svc) {
            if (kv.piano_roll_theme !== undefined) {
                svc.state.pianoRollTheme = SomfRuntime.clampInt(kv.piano_roll_theme, 0, 3, 0);
            } else if (kv.light_piano_roll !== undefined) {
                svc.state.pianoRollTheme = SomfRuntime.parseBool(kv.light_piano_roll, false) ? 1 : 0;
            }
            if (kv.last_light_theme !== undefined) {
                svc.state.lastLightTheme = SomfRuntime.clampInt(kv.last_light_theme, 1, 3, 1);
            } else if (svc.state.pianoRollTheme >= 1 && svc.state.pianoRollTheme <= 3) {
                svc.state.lastLightTheme = svc.state.pianoRollTheme;
            }
        },

        onSerializeState: function (svc) {
            return {
                piano_roll_theme: svc.state.pianoRollTheme,
                last_light_theme: svc.state.lastLightTheme,
                light_piano_roll: svc.state.pianoRollTheme > 0 ? 1 : 0
            };
        },

        onInit: function (svc) {
            var pTheme = svc.paramList.addInteger(0, 3, "pianoRollTheme");
            pTheme.default = 0;
            pTheme.value = SomfRuntime.clampInt(svc.state.pianoRollTheme, 0, 3, 0);
            svc.modStore.pianoRollThemeParam = pTheme;

            svc.bindParam("pianoRollTheme", function (param) {
                var val = SomfRuntime.clampInt(param.value, 0, 3, 0);
                svc.state.pianoRollTheme = val;
                if (val >= 1 && val <= 3) {
                    svc.state.lastLightTheme = val;
                }
                svc.persistState(true);
                SomfRuntime.log((SomfRuntime.isZh() ? "钢琴卷帘主题: " : "Piano Roll Theme: ") + themeLabel(val));
            });
        },

        onSyncParams: function (svc) {
            if (svc.modStore.pianoRollThemeParam) {
                svc.modStore.pianoRollThemeParam.value = SomfRuntime.clampInt(svc.state.pianoRollTheme, 0, 3, 0);
            }
        },

        commands: {
            "light-piano-roll:toggle": function (svc) {
                if (!svc) return;
                if (svc.state.pianoRollTheme > 0) {
                    svc.state.lastLightTheme = svc.state.pianoRollTheme;
                    svc.state.pianoRollTheme = 0;
                } else {
                    svc.state.pianoRollTheme = SomfRuntime.clampInt(svc.state.lastLightTheme, 1, 3, 1);
                }
                svc.persistState(true);
                svc.syncAllParamsFromState();
                SomfRuntime.log((SomfRuntime.isZh() ? "钢琴卷帘主题: " : "Piano Roll Theme: ") + themeLabel(svc.state.pianoRollTheme));
            }
        }
    });
})();
