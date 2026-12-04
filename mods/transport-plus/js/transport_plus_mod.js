(function () {
    SomfRuntime.registerMod({
        id: "transport-plus",
        defaultState: {
            lockPlayheadBarOnTempo: true
        },

        onLoadState: function (kv, svc) {
            if (kv.lock_playhead_bar_on_tempo !== undefined) {
                svc.state.lockPlayheadBarOnTempo = SomfRuntime.parseBool(kv.lock_playhead_bar_on_tempo, true);
            }
        },

        onSerializeState: function (svc) {
            return {
                lock_playhead_bar_on_tempo: svc.state.lockPlayheadBarOnTempo ? 1 : 0
            };
        },

        onInit: function (svc) {
            var pLock = svc.paramList.addParam("lockPlayheadBarOnTempo");
            pLock.default = true;
            pLock.value = !!svc.state.lockPlayheadBarOnTempo;
            svc.modStore.lockPlayheadBarOnTempoParam = pLock;

            svc.bindParam("lockPlayheadBarOnTempo", function (param) {
                svc.state.lockPlayheadBarOnTempo = !!param.value;
                svc.persistState(true);
                SomfRuntime.log((SomfRuntime.isZh() ? "变速锚定播放线小节: " : "Tempo Bar Lock: ") + (svc.state.lockPlayheadBarOnTempo ? "ON" : "OFF"));
            });
        },

        onSyncParams: function (svc) {
            if (svc.modStore.lockPlayheadBarOnTempoParam) {
                svc.modStore.lockPlayheadBarOnTempoParam.value = !!svc.state.lockPlayheadBarOnTempo;
            }
        },

        commands: {
            "transport-plus:toggle-tempo-lock": function (svc) {
                if (!svc) return;
                svc.state.lockPlayheadBarOnTempo = !svc.state.lockPlayheadBarOnTempo;
                svc.persistState(true);
                svc.syncAllParamsFromState();
                SomfRuntime.log((SomfRuntime.isZh() ? "变速锚定播放线小节: " : "Tempo Bar Lock: ") + (svc.state.lockPlayheadBarOnTempo ? "ON" : "OFF"));
            }
        }
    });
})();
