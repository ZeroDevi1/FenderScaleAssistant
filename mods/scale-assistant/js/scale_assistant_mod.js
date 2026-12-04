(function () {
    var kRootNames = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"];
    var kScalePresets = [
        { mask: 0x0AB5, en: "Major", zh: "大调 (Major)" },
        { mask: 0x05AD, en: "Natural Minor", zh: "自然小调 (Aeolian)" },
        { mask: 0x09AD, en: "Harmonic Minor", zh: "和声小调" },
        { mask: 0x0AAD, en: "Melodic Minor", zh: "旋律小调" },
        { mask: 0x06AD, en: "Dorian", zh: "多利亚 (Dorian)" },
        { mask: 0x05AB, en: "Phrygian", zh: "弗里吉亚 (Phrygian)" },
        { mask: 0x0AD5, en: "Lydian", zh: "利底亚 (Lydian)" },
        { mask: 0x06B5, en: "Mixolydian", zh: "混合利底亚" },
        { mask: 0x056B, en: "Locrian", zh: "洛克里亚 (Locrian)" },
        { mask: 0x0295, en: "Major Pentatonic", zh: "大调五声" },
        { mask: 0x04A9, en: "Minor Pentatonic", zh: "小调五声" },
        { mask: 0x04E9, en: "Blues", zh: "布鲁斯 (Blues)" },
        { mask: 0x0555, en: "Whole Tone", zh: "全音阶" },
        { mask: 0x0B6D, en: "Diminished (W-H)", zh: "减音阶 (全-半)" },
        { mask: 0x06DB, en: "Diminished (H-W)", zh: "减音阶 (半-全)" },
        { mask: 0x05B3, en: "Phrygian Dominant", zh: "弗里吉亚属音阶" }
    ];

    // 导出只读音阶预设表，供其他 Mod（如 chord-assistant）查询对齐
    SomfRuntime.scalePresets = kScalePresets;

    function scaleSourceLabel(src) {
        if (SomfRuntime.isZh()) {
            if (src === 1) return "锁定参考音阶";
            if (src === 2) return "跟随和弦轨";
            return "宿主调式";
        }
        if (src === 1) return "Locked Scale";
        if (src === 2) return "Chord Track";
        return "Host Scale";
    }

    function normalizeScaleName(s) {
        return String(s || "").toLowerCase().replace(/[^a-z0-9]+/g, "");
    }

    function setParamValueCompat(param, val) {
        if (!param) return false;
        try {
            if (typeof param.setValue === "function") {
                param.setValue(val, true);
                return true;
            }
        } catch (e) {}
        try {
            param.value = val;
            return true;
        } catch (e) {}
        return false;
    }

    function findHostMusicalScaleController() {
        if (!Host || !Host.Objects || !Host.Objects.getObjectByUrl) return null;
        var urls = [
            "studioapp/DocumentManager/ActiveDocument/Editor/MusicEditor",
            "object://studioapp/DocumentManager/ActiveDocument/Editor/MusicEditor",
            "studioapp/DocumentManager/ActiveDocument/EditEnvironment/ActiveEditor",
            "object://studioapp/DocumentManager/ActiveDocument/EditEnvironment/ActiveEditor"
        ];
        for (var i = 0; i < urls.length; i++) {
            try {
                var ed = Host.Objects.getObjectByUrl(urls[i]);
                if (!ed) continue;
                var ms = (typeof ed.find === "function") ? ed.find("MusicalScale") : null;
                if (ms && typeof ms.findParameter === "function") {
                    return ms;
                }
            } catch (e) {}
        }
        return null;
    }

    function tryApplyHostMusicalScale(rootPc, preset) {
        try {
            var ms = findHostMusicalScaleController();
            if (!ms) return false;

            var rootParam = ms.findParameter("rootNote");
            var scaleParam = ms.findParameter("scale");
            if (!rootParam || !scaleParam) return false;

            var targetAliases = [normalizeScaleName(preset.en)];
            if (preset.en === "Major") targetAliases.push("ionian", "大调");
            else if (preset.en === "Natural Minor") targetAliases.push("minor", "aeolian", "natminor", "自然小调");
            else if (preset.en === "Harmonic Minor") targetAliases.push("harminor", "和声小调");
            else if (preset.en === "Melodic Minor") targetAliases.push("melminor", "旋律小调");
            else if (preset.en === "Major Pentatonic") targetAliases.push("majpenta", "大调五声");
            else if (preset.en === "Minor Pentatonic") targetAliases.push("minpenta", "小调五声");
            else if (preset.en === "Whole Tone") targetAliases.push("wholetone", "全音阶");

            var matchedScale = false;
            // 方式 1：若 scale 参数是离散枚举，先尝试通过 stringList / fromString 匹配宿主原生预设
            if (typeof scaleParam.fromString === "function") {
                try {
                    if (scaleParam.fromString(preset.en)) {
                        matchedScale = true;
                    }
                } catch (e) {}
            }
            if (!matchedScale && scaleParam.stringList && scaleParam.stringList.length > 0) {
                for (var idx = 0; idx < scaleParam.stringList.length; idx++) {
                    var norm = normalizeScaleName(scaleParam.stringList[idx]);
                    for (var a = 0; a < targetAliases.length; a++) {
                        if (norm === targetAliases[a]) {
                            if (setParamValueCompat(scaleParam, idx)) {
                                matchedScale = true;
                            }
                            break;
                        }
                    }
                    if (matchedScale) break;
                }
            }
            if (!matchedScale) {
                // 方式 2：直接赋预设英文名并读回验证（适配字符串型 scale 参数）
                var prevVal = scaleParam.value;
                try {
                    if (typeof scaleParam.string !== "undefined") {
                        scaleParam.string = preset.en;
                        var curNorm = normalizeScaleName(scaleParam.string);
                        for (var b = 0; b < targetAliases.length; b++) {
                            if (curNorm === targetAliases[b]) {
                                matchedScale = true;
                                break;
                            }
                        }
                    }
                } catch (e) {}
                if (!matchedScale) {
                    setParamValueCompat(scaleParam, prevVal);
                }
            }

            if (!matchedScale) {
                // 方式 3：若宿主将名称存在 Presets 子对象，尝试通过 Presets/presetName 载入
                try {
                    var presetsCtrl = (typeof ms.find === "function") ? ms.find("Presets") : null;
                    var presetNameParam = (presetsCtrl && typeof presetsCtrl.findParameter === "function")
                        ? presetsCtrl.findParameter("presetName")
                        : null;
                    if (presetNameParam) {
                        var prevName = presetNameParam.string || presetNameParam.value;
                        if (typeof presetNameParam.fromString === "function" && presetNameParam.fromString(preset.en)) {
                            matchedScale = true;
                        } else if (setParamValueCompat(presetNameParam, preset.en)) {
                            var afterName = normalizeScaleName(presetNameParam.string || presetNameParam.value);
                            if (afterName === normalizeScaleName(preset.en)) {
                                matchedScale = true;
                            } else {
                                setParamValueCompat(presetNameParam, prevName);
                            }
                        }
                    }
                } catch (e) {}
            }

            if (!matchedScale) {
                return false;
            }

            return setParamValueCompat(rootParam, SomfRuntime.clampInt(rootPc, 0, 11, 0));
        } catch (e) {
            SomfRuntime.log("tryApplyHostMusicalScale error: " + e);
            return false;
        }
    }

    function toHexMask(mask) {
        var hex = (mask & 0x0FFF).toString(16).toUpperCase();
        while (hex.length < 3) hex = "0" + hex;
        return hex;
    }

    SomfRuntime.registerMod({
        id: "scale-assistant",
        defaultState: {
            followScale: false,
            rootMark: false,
            outOfScaleAlert: false,
            scaleDegreeMode: 0,
            lastDegreeStyle: 1,
            scaleSource: 0,
            customRoot: 0,
            customScaleIndex: 0
        },

        onLoadState: function (kv, svc) {
            var s = svc.state;
            if (kv.follow_scale !== undefined) s.followScale = SomfRuntime.parseBool(kv.follow_scale, false);
            if (kv.root_mark !== undefined) s.rootMark = SomfRuntime.parseBool(kv.root_mark, false);
            if (kv.out_of_scale_alert !== undefined) s.outOfScaleAlert = SomfRuntime.parseBool(kv.out_of_scale_alert, false);
            if (kv.scale_degree_mode !== undefined) s.scaleDegreeMode = SomfRuntime.clampInt(kv.scale_degree_mode, 0, 2, 0);
            if (kv.last_degree_style !== undefined) {
                s.lastDegreeStyle = SomfRuntime.clampInt(kv.last_degree_style, 1, 2, 1);
            } else if (s.scaleDegreeMode >= 1 && s.scaleDegreeMode <= 2) {
                s.lastDegreeStyle = s.scaleDegreeMode;
            }
            if (kv.scale_source !== undefined) s.scaleSource = SomfRuntime.clampInt(kv.scale_source, 0, 2, 0);
            if (kv.custom_root !== undefined) s.customRoot = SomfRuntime.clampInt(kv.custom_root, 0, 11, 0);
            if (kv.custom_scale_index !== undefined) {
                s.customScaleIndex = SomfRuntime.clampInt(kv.custom_scale_index, 0, kScalePresets.length - 1, 0);
            } else if (kv.custom_scale_mask !== undefined) {
                var parsedMask = parseInt(kv.custom_scale_mask, 16) & 0x0FFF;
                for (var i = 0; i < kScalePresets.length; i++) {
                    if (kScalePresets[i].mask === parsedMask) {
                        s.customScaleIndex = i;
                        break;
                    }
                }
            }
        },

        onSerializeState: function (svc) {
            var s = svc.state;
            var preset = kScalePresets[SomfRuntime.clampInt(s.customScaleIndex, 0, kScalePresets.length - 1, 0)] || kScalePresets[0];
            return {
                follow_scale: s.followScale ? 1 : 0,
                root_mark: s.rootMark ? 1 : 0,
                out_of_scale_alert: s.outOfScaleAlert ? 1 : 0,
                scale_degree_mode: s.scaleDegreeMode,
                last_degree_style: s.lastDegreeStyle,
                scale_source: s.scaleSource,
                custom_root: s.customRoot,
                custom_scale_index: s.customScaleIndex,
                custom_scale_mask: toHexMask(preset.mask)
            };
        },

        onInit: function (svc) {
            var s = svc.state;
            var zh = SomfRuntime.isZh();
            var st = svc.modStore;

            st.followScaleParam = svc.paramList.addParam("followScale");
            st.followScaleParam.default = false;
            st.followScaleParam.value = !!s.followScale;

            st.rootMarkParam = svc.paramList.addParam("rootMark");
            st.rootMarkParam.default = false;
            st.rootMarkParam.value = !!s.rootMark;

            st.outOfScaleAlertParam = svc.paramList.addParam("outOfScaleAlert");
            st.outOfScaleAlertParam.default = false;
            st.outOfScaleAlertParam.value = !!s.outOfScaleAlert;

            st.scaleDegreesEnabledParam = svc.paramList.addParam("scaleDegreesEnabled");
            st.scaleDegreesEnabledParam.default = false;
            st.scaleDegreesEnabledParam.value = (s.scaleDegreeMode > 0);

            st.scaleDegreeStyleParam = svc.paramList.addInteger(1, 2, "scaleDegreeStyle");
            st.scaleDegreeStyleParam.default = 1;
            st.scaleDegreeStyleParam.value = (s.scaleDegreeMode > 0) ? s.scaleDegreeMode : s.lastDegreeStyle;

            st.scaleSourceParam = svc.paramList.addList("scaleSource");
            st.scaleSourceParam.appendString(zh ? "宿主调式" : "Host Scale");
            st.scaleSourceParam.appendString(zh ? "锁定音阶" : "Locked Scale");
            st.scaleSourceParam.appendString(zh ? "跟随和弦轨" : "Chord Track");
            st.scaleSourceParam.value = SomfRuntime.clampInt(s.scaleSource, 0, 2, 0);

            st.isCustomScaleModeParam = svc.paramList.addParam("isCustomScaleMode");
            st.isCustomScaleModeParam.default = false;
            st.isCustomScaleModeParam.value = (s.scaleSource === 1);

            st.customRootParam = svc.paramList.addList("customRoot");
            for (var r = 0; r < kRootNames.length; r++) {
                st.customRootParam.appendString(kRootNames[r]);
            }
            st.customRootParam.value = SomfRuntime.clampInt(s.customRoot, 0, 11, 0);

            st.customScaleParam = svc.paramList.addList("customScale");
            for (var p = 0; p < kScalePresets.length; p++) {
                st.customScaleParam.appendString(zh ? kScalePresets[p].zh : kScalePresets[p].en);
            }
            st.customScaleParam.value = SomfRuntime.clampInt(s.customScaleIndex, 0, kScalePresets.length - 1, 0);

            svc.bindParam("followScale", function (param) {
                svc.state.followScale = !!param.value;
                svc.persistState(true);
            });
            svc.bindParam("rootMark", function (param) {
                svc.state.rootMark = !!param.value;
                svc.persistState(true);
            });
            svc.bindParam("outOfScaleAlert", function (param) {
                svc.state.outOfScaleAlert = !!param.value;
                svc.persistState(true);
            });
            svc.bindParam("scaleDegreesEnabled", function (param) {
                svc.state.scaleDegreeMode = param.value ? SomfRuntime.clampInt(svc.state.lastDegreeStyle, 1, 2, 1) : 0;
                svc.persistState(true);
            });
            svc.bindParam("scaleDegreeStyle", function (param) {
                var styleVal = SomfRuntime.clampInt(param.value, 1, 2, 1);
                svc.state.lastDegreeStyle = styleVal;
                if (svc.state.scaleDegreeMode > 0) {
                    svc.state.scaleDegreeMode = styleVal;
                }
                svc.persistState(true);
            });
            svc.bindParam("scaleSource", function (param) {
                svc.state.scaleSource = SomfRuntime.clampInt(param.value, 0, 2, 0);
                svc.syncSilent(function () {
                    if (st.isCustomScaleModeParam) {
                        st.isCustomScaleModeParam.value = (svc.state.scaleSource === 1);
                    }
                });
                svc.persistState(true);
            });
            svc.bindParam("customRoot", function (param) {
                svc.state.customRoot = SomfRuntime.clampInt(param.value, 0, 11, 0);
                svc.persistState(true);
            });
            svc.bindParam("customScale", function (param) {
                svc.state.customScaleIndex = SomfRuntime.clampInt(param.value, 0, kScalePresets.length - 1, 0);
                svc.persistState(true);
            });

            // 跨 Mod 事件解耦：接收 Chord Assistant 推算出的调式同步请求
            // 选项 B：优先同步写入宿主当前编辑器的原生 MusicalScale（上方「音阶」同步更新并切为宿主调式）；
            // 若当前无活动 MusicEditor 或宿主原生不含该扩展调式，则自动回退至「锁定音阶」确保必生效。
            SomfRuntime.on("scale-assistant:lock-scale", function (payload) {
                if (!payload) return;
                var targetRoot = SomfRuntime.clampInt(payload.root, 0, 11, 0);
                var targetScaleIdx = SomfRuntime.clampInt(payload.scaleIndex, 0, kScalePresets.length - 1, 0);
                var preset = kScalePresets[targetScaleIdx] || kScalePresets[0];

                svc.state.customRoot = targetRoot;
                svc.state.customScaleIndex = targetScaleIdx;
                svc.state.followScale = true;

                if (tryApplyHostMusicalScale(targetRoot, preset)) {
                    svc.state.scaleSource = 0; // 宿主调式已直接同步，统一显示不割裂
                    svc.persistState(true);
                    svc.syncAllParamsFromState();
                    SomfRuntime.log((SomfRuntime.isZh() ? "已同步推算调式至宿主音阶：" : "Synced inferred scale to host MusicalScale: ") + (payload.label || preset.en));
                } else {
                    svc.state.scaleSource = 1; // 宿主不含该扩展调式或未开编辑器，安全回退锁定参考音阶
                    svc.persistState(true);
                    svc.syncAllParamsFromState();
                    SomfRuntime.log((SomfRuntime.isZh() ? "宿主未匹配该调式，已回退锁定参考音阶：" : "Fallback locked scale: ") + (payload.label || preset.en));
                }
            });
        },

        onSyncParams: function (svc) {
            var s = svc.state;
            var st = svc.modStore;
            if (st.followScaleParam) st.followScaleParam.value = !!s.followScale;
            if (st.rootMarkParam) st.rootMarkParam.value = !!s.rootMark;
            if (st.outOfScaleAlertParam) st.outOfScaleAlertParam.value = !!s.outOfScaleAlert;
            if (st.scaleDegreesEnabledParam) st.scaleDegreesEnabledParam.value = (s.scaleDegreeMode > 0);
            if (st.scaleDegreeStyleParam) st.scaleDegreeStyleParam.value = (s.scaleDegreeMode > 0) ? s.scaleDegreeMode : s.lastDegreeStyle;
            if (st.scaleSourceParam) st.scaleSourceParam.value = SomfRuntime.clampInt(s.scaleSource, 0, 2, 0);
            if (st.isCustomScaleModeParam) st.isCustomScaleModeParam.value = (s.scaleSource === 1);
            if (st.customRootParam) st.customRootParam.value = SomfRuntime.clampInt(s.customRoot, 0, 11, 0);
            if (st.customScaleParam) st.customScaleParam.value = SomfRuntime.clampInt(s.customScaleIndex, 0, kScalePresets.length - 1, 0);
        },

        commands: {
            "scale-assistant:toggle-guide": function (svc) {
                if (!svc) return;
                svc.state.followScale = !svc.state.followScale;
                svc.persistState(true);
                svc.syncAllParamsFromState();
            },
            "scale-assistant:toggle-root": function (svc) {
                if (!svc) return;
                svc.state.rootMark = !svc.state.rootMark;
                svc.persistState(true);
                svc.syncAllParamsFromState();
            },
            "scale-assistant:toggle-alert": function (svc) {
                if (!svc) return;
                svc.state.outOfScaleAlert = !svc.state.outOfScaleAlert;
                svc.persistState(true);
                svc.syncAllParamsFromState();
            },
            "scale-assistant:toggle-degrees": function (svc) {
                if (!svc) return;
                if (svc.state.scaleDegreeMode > 0) {
                    svc.state.lastDegreeStyle = svc.state.scaleDegreeMode;
                    svc.state.scaleDegreeMode = 0;
                } else {
                    svc.state.scaleDegreeMode = SomfRuntime.clampInt(svc.state.lastDegreeStyle, 1, 2, 1);
                }
                svc.persistState(true);
                svc.syncAllParamsFromState();
            },
            "scale-assistant:cycle-source": function (svc) {
                if (!svc) return;
                svc.state.scaleSource = (svc.state.scaleSource + 1) % 3;
                svc.persistState(true);
                svc.syncAllParamsFromState();
                SomfRuntime.log((SomfRuntime.isZh() ? "参考音阶来源: " : "Scale Source: ") + scaleSourceLabel(svc.state.scaleSource));
            },
            "scale-assistant:refresh": function (svc) {
                if (!svc) return;
                svc.persistState(true);
                svc.syncAllParamsFromState();
            }
        }
    });
})();
