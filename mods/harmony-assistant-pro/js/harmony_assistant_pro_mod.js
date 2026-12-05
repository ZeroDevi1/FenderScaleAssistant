(function () {
    // ========================================================================
    // Harmony Assistant Pro — 钢琴卷帘和弦编配与快捷键增强 Mod
    // 100% 纯 JS EditTask（原生 Undo/Redo + 快捷键绑定）+ 原生 CCL 检查器插槽
    // ========================================================================

    var MOD_ID = "harmony-assistant-pro";

    var kSharpNames = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
    var kFlatNames  = ["C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"];
    var kMusicalNames = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"];

    // 聚簇时间容差（musical 拍数：1.0 = 四分音符）
    var kClusterTolerances = [0.03125, 0.0625, 0.125, 0.25];

    // 和弦识别模板（按辨识清晰度与常见度排序）
    var kChordTemplates = [
        { quality: "maj",   suffix: "",      ivs: [0, 4, 7],             core: [0, 4, 7] },
        { quality: "min",   suffix: "m",     ivs: [0, 3, 7],             core: [0, 3, 7] },
        { quality: "maj7",  suffix: "maj7",  ivs: [0, 4, 7, 11],         core: [0, 4, 11] },
        { quality: "dom7",  suffix: "7",     ivs: [0, 4, 7, 10],         core: [0, 4, 10] },
        { quality: "min7",  suffix: "m7",    ivs: [0, 3, 7, 10],         core: [0, 3, 10] },
        { quality: "m7b5",  suffix: "m7b5",  ivs: [0, 3, 6, 10],         core: [0, 3, 6, 10] },
        { quality: "dim7",  suffix: "dim7",  ivs: [0, 3, 6, 9],          core: [0, 3, 6, 9] },
        { quality: "dim",   suffix: "dim",   ivs: [0, 3, 6],             core: [0, 3, 6] },
        { quality: "aug",   suffix: "aug",   ivs: [0, 4, 8],             core: [0, 4, 8] },
        { quality: "sus4",  suffix: "sus4",  ivs: [0, 5, 7],             core: [0, 5, 7] },
        { quality: "sus2",  suffix: "sus2",  ivs: [0, 2, 7],             core: [0, 2, 7] },
        { quality: "7sus4", suffix: "7sus4", ivs: [0, 5, 7, 10],         core: [0, 5, 10] },
        { quality: "mMaj7", suffix: "mMaj7", ivs: [0, 3, 7, 11],         core: [0, 3, 11] },
        { quality: "maj6",  suffix: "6",     ivs: [0, 4, 7, 9],          core: [0, 4, 9] },
        { quality: "min6",  suffix: "m6",    ivs: [0, 3, 7, 9],          core: [0, 3, 9] },
        { quality: "maj9",  suffix: "maj9",  ivs: [0, 4, 7, 11, 2],      core: [0, 4, 11, 2] },
        { quality: "dom9",  suffix: "9",     ivs: [0, 4, 7, 10, 2],      core: [0, 4, 10, 2] },
        { quality: "min9",  suffix: "m9",    ivs: [0, 3, 7, 10, 2],      core: [0, 3, 10, 2] },
        { quality: "add9",  suffix: "add9",  ivs: [0, 4, 7, 2],          core: [0, 4, 2] },
        { quality: "madd9", suffix: "madd9", ivs: [0, 3, 7, 2],          core: [0, 3, 2] },
        { quality: "69",    suffix: "6/9",   ivs: [0, 4, 7, 9, 2],       core: [0, 4, 9, 2] },
        { quality: "min11", suffix: "m11",   ivs: [0, 3, 7, 10, 2, 5],   core: [0, 3, 10, 5] },
        { quality: "dom13", suffix: "13",    ivs: [0, 4, 7, 10, 2, 9],   core: [0, 4, 10, 9] },
        { quality: "maj13", suffix: "maj13", ivs: [0, 4, 7, 11, 2, 9],   core: [0, 4, 11, 9] },
        { quality: "9sus4", suffix: "9sus4", ivs: [0, 5, 7, 10, 2],      core: [0, 5, 10, 2] },
        { quality: "5th",   suffix: "5",     ivs: [0, 7],                core: [0, 7] }
    ];

    function mod12(v) {
        var r = v % 12;
        return r < 0 ? (r + 12) : r;
    }

    function clampPitch(p) {
        if (p < 0) return 0;
        if (p > 127) return 127;
        return Math.round(p);
    }

    function pitchName(midi) {
        var oct = Math.floor(midi / 12) - 2;
        return kMusicalNames[mod12(midi)] + oct;
    }

    function pcName(pc) {
        return kMusicalNames[mod12(pc)];
    }

    function uniqueSortedNumbers(arr) {
        var copy = arr.slice().sort(function (a, b) { return a - b; });
        var out = [];
        for (var i = 0; i < copy.length; i++) {
            if (i === 0 || copy[i] !== copy[i - 1]) {
                out.push(copy[i]);
            }
        }
        return out;
    }

    function hasValue(arr, v) {
        for (var i = 0; i < arr.length; i++) {
            if (arr[i] === v) return true;
        }
        return false;
    }

    // ------------------------------------------------------------------------
    // 状态与状态栏更新
    // ------------------------------------------------------------------------
    function setStatus(svc, text) {
        if (!svc) return;
        svc.state.harmonyStatusText = String(text || "");
        if (svc.modStore && svc.modStore.harmony && svc.modStore.harmony.statusParam) {
            svc.syncSilent(function () {
                try {
                    svc.modStore.harmony.statusParam.value = svc.state.harmonyStatusText;
                } catch (e) {}
            });
        }
    }

    function getTolerance(svc) {
        var idx = svc && svc.state ? SomfRuntime.clampInt(svc.state.harmonyClusterTol, 0, kClusterTolerances.length - 1, 1) : 1;
        return kClusterTolerances[idx];
    }

    // ------------------------------------------------------------------------
    // 从 MusicEdit context 采集音符并按时间切片聚簇为和弦
    // ------------------------------------------------------------------------
    function collectNotes(context) {
        if (!context || !context.iterator || !context.functions) {
            return [];
        }
        var iterator = context.iterator;
        var items = [];
        try {
            if (typeof iterator.first === "function") {
                iterator.first();
            }
            while (!iterator.done()) {
                var ev = iterator.next();
                if (!ev) continue;
                var startVal = 0;
                var lenVal = 0.25;
                try {
                    startVal = (typeof ev.start === "number") ? ev.start : (ev.startTime ? ev.startTime.musical : 0);
                } catch (e1) {}
                try {
                    lenVal = (typeof ev.length === "number") ? ev.length :
                        ((ev.endTime && ev.startTime) ? (ev.endTime.musical - ev.startTime.musical) : 0.25);
                } catch (e2) {}
                if (!(lenVal > 0)) lenVal = 0.25;

                var vel = 0.78;
                try {
                    if (typeof ev.velocity === "number") vel = ev.velocity;
                } catch (e3) {}

                var reg = null;
                try {
                    if (ev.region) reg = ev.region;
                } catch (e4) {}

                items.push({
                    event: ev,
                    pitch: Math.round(ev.pitch),
                    velocity: vel,
                    start: startVal,
                    length: lenVal,
                    end: startVal + lenVal,
                    region: reg || context.activeRegion || null
                });
            }
        } catch (e) {
            SomfRuntime.log("[HarmonyPro] collectNotes failed: " + e);
        }

        items.sort(function (a, b) {
            if (Math.abs(a.start - b.start) > 1e-6) return a.start - b.start;
            return a.pitch - b.pitch;
        });
        return items;
    }

    function clusterNotesIntoChords(notes, tolerance) {
        if (!notes || notes.length === 0) return [];
        var tol = (typeof tolerance === "number" && tolerance >= 0) ? tolerance : 0.0625;
        var clusters = [];
        var current = [notes[0]];
        var anchorStart = notes[0].start;

        for (var i = 1; i < notes.length; i++) {
            var n = notes[i];
            if (n.start - anchorStart <= tol + 1e-6) {
                current.push(n);
            } else {
                current.sort(function (a, b) { return a.pitch - b.pitch; });
                clusters.push(buildClusterMeta(current));
                current = [n];
                anchorStart = n.start;
            }
        }
        current.sort(function (a, b) { return a.pitch - b.pitch; });
        clusters.push(buildClusterMeta(current));
        return clusters;
    }

    function buildClusterMeta(noteList) {
        var sumStart = 0;
        var sumLen = 0;
        var sumVel = 0;
        var minStart = noteList[0].start;
        var maxEnd = noteList[0].end;
        for (var i = 0; i < noteList.length; i++) {
            sumStart += noteList[i].start;
            sumLen += noteList[i].length;
            sumVel += noteList[i].velocity;
            if (noteList[i].start < minStart) minStart = noteList[i].start;
            if (noteList[i].end > maxEnd) maxEnd = noteList[i].end;
        }
        return {
            notes: noteList,
            anchorStart: minStart,
            avgStart: sumStart / noteList.length,
            avgLength: Math.max(0.0625, sumLen / noteList.length),
            avgVelocity: Math.min(1.0, Math.max(0.15, sumVel / noteList.length)),
            region: noteList[0].region || null
        };
    }

    // 安全插入新音符（遵循宿主 musicedit.package::Util.js::insertNewNote 精确调用链）
    function insertNewNote(context, region, pitch, velocity, start, length) {
        var functions = context && context.functions;
        var targetRegion = region || (context && context.activeRegion);
        if (!functions || !targetRegion) return null;
        var clamped = clampPitch(pitch);
        var vel = Math.min(1.0, Math.max(0.05, velocity));
        var len = Math.max(0.03125, length);
        var note = functions.createEvent("Note");
        if (!note) return null;
        functions.insertEvent(targetRegion, note);
        functions.modifyPitch(note, clamped);
        functions.modifyVelocity(note, vel);
        if (typeof functions.freezeVelocity === "function") {
            functions.freezeVelocity(note);
        }
        functions.resizeEvent(note, len);
        functions.moveEvent(note, start);
        return note;
    }

    // 用新音高列表就地更新一个和弦簇：优先复用既有音符事件，仅在数量变化时增删
    function applyPitchesToCluster(context, cluster, targetPitches) {
        var functions = context.functions;
        var existing = cluster.notes;
        var sorted = uniqueSortedNumbers(targetPitches.map(clampPitch));
        if (sorted.length === 0) return;

        var reuseCount = Math.min(existing.length, sorted.length);
        for (var i = 0; i < reuseCount; i++) {
            if (existing[i].pitch !== sorted[i]) {
                functions.modifyPitch(existing[i].event, sorted[i]);
                existing[i].pitch = sorted[i];
            }
        }

        if (sorted.length > existing.length) {
            for (var j = existing.length; j < sorted.length; j++) {
                insertNewNote(
                    context,
                    cluster.region || context.activeRegion,
                    sorted[j],
                    cluster.avgVelocity * 0.94,
                    cluster.anchorStart,
                    cluster.avgLength
                );
            }
        } else if (existing.length > sorted.length) {
            for (var k = sorted.length; k < existing.length; k++) {
                functions.deleteEvent(existing[k].event);
            }
        }
    }

    // ------------------------------------------------------------------------
    // 和弦识别与宿主参考音阶读取
    // ------------------------------------------------------------------------
    function readActiveScaleMask(context, svc) {
        // 1. 优先读当前 MusicEditor 的 musicalScale
        try {
            var ms = (context && context.musicalScale) ||
                (context && context.editor && context.editor.model && context.editor.model.musicalScale);
            if (ms && typeof ms.contains === "function") {
                var mask = 0;
                for (var pc = 0; pc < 12; pc++) {
                    if (ms.contains(pc)) mask |= (1 << pc);
                }
                if (mask !== 0) {
                    var root = (typeof ms.rootNote === "number") ? mod12(ms.rootNote) : 0;
                    return { root: root, mask: mask };
                }
            }
        } catch (e) {}

        // 2. 回退读取 scale-assistant 的锁定音阶设置
        if (svc && svc.state && SomfRuntime.scalePresets) {
            var idx = SomfRuntime.clampInt(svc.state.customScaleIndex, 0, SomfRuntime.scalePresets.length - 1, 0);
            var r = SomfRuntime.clampInt(svc.state.customRoot, 0, 11, 0);
            var relMask = SomfRuntime.scalePresets[idx].mask;
            var absMask = 0;
            for (var s = 0; s < 12; s++) {
                if (relMask & (1 << s)) absMask |= (1 << mod12(r + s));
            }
            return { root: r, mask: absMask };
        }
        return null;
    }

    function detectChord(notes) {
        var bassPitch = notes[0].pitch;
        var bassPc = mod12(bassPitch);
        var pcs = [];
        for (var i = 0; i < notes.length; i++) {
            var pc = mod12(notes[i].pitch);
            if (!hasValue(pcs, pc)) pcs.push(pc);
        }

        if (pcs.length === 1) {
            return {
                root: bassPc,
                bassPc: bassPc,
                quality: "maj",
                suffix: "",
                family: "maj",
                pcs: pcs,
                displayName: pcName(bassPc)
            };
        }

        var best = null;
        var bestScore = -1e9;

        for (var rIdx = 0; rIdx < pcs.length; rIdx++) {
            var candRoot = pcs[rIdx];
            var relPcs = [];
            for (var p = 0; p < pcs.length; p++) {
                relPcs.push(mod12(pcs[p] - candRoot));
            }

            for (var t = 0; t < kChordTemplates.length; t++) {
                var tpl = kChordTemplates[t];
                var matched = 0;
                var extra = 0;
                var missing = 0;
                var coreMissing = 0;

                for (var a = 0; a < relPcs.length; a++) {
                    if (hasValue(tpl.ivs, relPcs[a])) matched++;
                    else extra++;
                }
                for (var b = 0; b < tpl.ivs.length; b++) {
                    if (!hasValue(relPcs, tpl.ivs[b])) missing++;
                }
                for (var c = 0; c < tpl.core.length; c++) {
                    if (!hasValue(relPcs, tpl.core[c])) coreMissing++;
                }

                var score = matched * 12 - extra * 14 - missing * 4 - coreMissing * 18;
                if (candRoot === bassPc) score += 5.5;
                if (hasValue(relPcs, 7)) score += 1.5;
                // 避免在 3 音时把简单三和弦误判为缺音的九/十一和弦
                score -= tpl.ivs.length * 0.35;

                if (score > bestScore) {
                    bestScore = score;
                    best = {
                        root: candRoot,
                        bassPc: bassPc,
                        quality: tpl.quality,
                        suffix: tpl.suffix,
                        ivs: tpl.ivs
                    };
                }
            }
        }

        if (!best) {
            best = { root: bassPc, bassPc: bassPc, quality: "maj", suffix: "", ivs: [0, 4, 7] };
        }

        var family = classifyQualityFamily(best.quality);
        var disp = pcName(best.root) + best.suffix;
        if (best.bassPc !== best.root) {
            disp += "/" + pcName(best.bassPc);
        }

        return {
            root: best.root,
            bassPc: best.bassPc,
            quality: best.quality,
            suffix: best.suffix,
            family: family,
            pcs: pcs,
            displayName: disp
        };
    }

    function classifyQualityFamily(q) {
        if (q === "m7b5") return "halfdim";
        if (q === "dim" || q === "dim7") return "dim";
        if (q === "aug") return "aug";
        if (q === "sus4" || q === "sus2" || q === "7sus4" || q === "9sus4") return "sus";
        if (q === "dom7" || q === "dom9" || q === "dom13") return "dom";
        if (q === "min" || q === "min7" || q === "min9" || q === "min11" || q === "min6" || q === "madd9" || q === "mMaj7") return "min";
        return "maj";
    }

    // ------------------------------------------------------------------------
    // 1. 快速转位（向上转位 / 向下转位 / 还原密集原位）
    // ------------------------------------------------------------------------
    function invertClusterUp(cluster) {
        var notes = cluster.notes;
        if (notes.length < 2) return null;
        var pitches = notes.map(function (n) { return n.pitch; });
        var lowest = pitches[0];
        var highest = pitches[pitches.length - 1];
        var nextPitch = lowest + 12;
        while (nextPitch <= highest || hasValue(pitches, nextPitch)) {
            nextPitch += 12;
        }
        if (nextPitch > 127) {
            // 若升八度超出 MIDI 上限，整体先降一八度再转位，避免卡死
            var shifted = pitches.map(function (p) { return p - 12; });
            if (shifted[0] < 0) return null;
            var sLow = shifted[0];
            var sHigh = shifted[shifted.length - 1];
            var sNext = sLow + 12;
            while (sNext <= sHigh || hasValue(shifted, sNext)) sNext += 12;
            if (sNext > 127) return null;
            shifted[0] = sNext;
            return shifted;
        }
        pitches[0] = nextPitch;
        return pitches;
    }

    function invertClusterDown(cluster) {
        var notes = cluster.notes;
        if (notes.length < 2) return null;
        var pitches = notes.map(function (n) { return n.pitch; });
        var lowest = pitches[0];
        var highest = pitches[pitches.length - 1];
        var nextPitch = highest - 12;
        while (nextPitch >= lowest || hasValue(pitches, nextPitch)) {
            nextPitch -= 12;
        }
        if (nextPitch < 0) {
            var shifted = pitches.map(function (p) { return p + 12; });
            if (shifted[shifted.length - 1] > 127) return null;
            var sLow = shifted[0];
            var sHigh = shifted[shifted.length - 1];
            var sNext = sHigh - 12;
            while (sNext >= sLow || hasValue(shifted, sNext)) sNext -= 12;
            if (sNext < 0) return null;
            shifted[shifted.length - 1] = sNext;
            return shifted;
        }
        pitches[pitches.length - 1] = nextPitch;
        return pitches;
    }

    function resetClusterToRootPosition(cluster) {
        var notes = cluster.notes;
        if (notes.length < 2) return null;
        var info = detectChord(notes);
        var avgPitch = 0;
        for (var i = 0; i < notes.length; i++) avgPitch += notes[i].pitch;
        avgPitch /= notes.length;

        // 选取最贴近原平均音高偏下方的根音起始八度
        var targetBase = Math.round(avgPitch - 4);
        var bestRootPitch = info.root;
        var bestDist = 999;
        for (var oct = 1; oct <= 8; oct++) {
            var cand = oct * 12 + info.root;
            if (cand < 24 || cand > 96) continue;
            var d = Math.abs(cand - targetBase);
            if (d < bestDist) {
                bestDist = d;
                bestRootPitch = cand;
            }
        }

        // 将所有唯一音高类按相对根音升序紧密排列
        var rels = [];
        for (var j = 0; j < info.pcs.length; j++) {
            rels.push(mod12(info.pcs[j] - info.root));
        }
        rels.sort(function (a, b) { return a - b; });

        var out = [];
        for (var k = 0; k < rels.length; k++) {
            out.push(clampPitch(bestRootPitch + rels[k]));
        }
        // 若原和弦存在八度重复音，向下补齐根音八度以保留音符数
        var extraOct = 1;
        while (out.length < notes.length) {
            var dup = bestRootPitch - extraOct * 12;
            if (dup >= 24 && !hasValue(out, dup)) {
                out.unshift(dup);
            } else {
                var upDup = bestRootPitch + extraOct * 12;
                if (upDup <= 120 && !hasValue(out, upDup)) out.push(upDup);
                else break;
            }
            extraOct++;
        }
        return { pitches: out, chord: info };
    }

    // ------------------------------------------------------------------------
    // 2. Drop 2 / Drop 3 / Drop 2 & 4 / Close / Open Voicing
    // ------------------------------------------------------------------------

    // 将和弦的唯一音高类紧密压在原最高旋律音之下（保护 Lead Voice）
    function buildCloseStackUnderTop(notes) {
        var topPitch = notes[notes.length - 1].pitch;
        var topPc = mod12(topPitch);
        var uniquePcs = [];
        for (var i = notes.length - 1; i >= 0; i--) {
            var pc = mod12(notes[i].pitch);
            if (!hasValue(uniquePcs, pc)) uniquePcs.push(pc);
        }

        // 按距 topPc 向下的最小半音距离排序（0 在最前，即 topPitch 本身）
        uniquePcs.sort(function (a, b) {
            var da = mod12(topPc - a);
            var db = mod12(topPc - b);
            return da - db;
        });

        var stackDesc = [];
        for (var j = 0; j < uniquePcs.length; j++) {
            var distDown = mod12(topPc - uniquePcs[j]);
            stackDesc.push(clampPitch(topPitch - distDown));
        }
        // 转为升序返回
        stackDesc.sort(function (a, b) { return a - b; });
        return stackDesc;
    }

    function preserveExtraBassDoublings(notes, baseVoicing) {
        var out = uniqueSortedNumbers(baseVoicing);
        var extraNeeded = notes.length - out.length;
        if (extraNeeded <= 0) return out;
        var low = out[0];
        var bassPc = mod12(notes[0].pitch);
        var cand = low - mod12(low - bassPc);
        if (cand >= low) cand -= 12;
        while (extraNeeded > 0 && cand >= 24) {
            if (!hasValue(out, cand)) {
                out.unshift(cand);
                extraNeeded--;
            }
            cand -= 12;
        }
        return uniqueSortedNumbers(out);
    }

    function applyDropVoicing(cluster, dropIndicesFromTop) {
        var notes = cluster.notes;
        if (notes.length < 3) return null;
        var closeStack = buildCloseStackUnderTop(notes);
        var k = closeStack.length;
        if (k < 3) return null;

        var result = closeStack.slice();
        for (var i = 0; i < dropIndicesFromTop.length; i++) {
            var rankFromTop = dropIndicesFromTop[i]; // 2 = 第2高音, 3 = 第3高音, 4 = 第4高音
            var idx = k - rankFromTop;
            if (idx >= 0 && idx < result.length) {
                var dropped = result[idx] - 12;
                if (dropped >= 12) {
                    result[idx] = dropped;
                }
            }
        }
        result = preserveExtraBassDoublings(notes, result);
        return result;
    }

    function applyCloseVoicingKeepTop(cluster) {
        var notes = cluster.notes;
        if (notes.length < 2) return null;
        var closeStack = buildCloseStackUnderTop(notes);
        return preserveExtraBassDoublings(notes, closeStack);
    }

    function applyOpenSpreadVoicing(cluster) {
        var notes = cluster.notes;
        if (notes.length < 3) return null;
        var closeStack = buildCloseStackUnderTop(notes);
        var k = closeStack.length;
        var out = closeStack.slice();

        if (k === 3) {
            // 开放三和弦：将中间音降八度或将最高音升八度（采用更宽广经典的中间音降八度，保证旋律音不动）
            if (out[1] - 12 >= 24) {
                out[1] -= 12;
            } else if (out[0] - 12 >= 24) {
                out[0] -= 12;
            }
        } else {
            // 4音及以上：低音降八度、次低或倒数第二音拉开，避免 C3 以下出现浑浊小三度
            if (out[0] - 12 >= 24) out[0] -= 12;
            if (k >= 4 && out[k - 2] - 12 >= 36 && !hasValue(out, out[k - 2] - 12)) {
                out[k - 2] -= 12;
            }
        }
        out = preserveExtraBassDoublings(notes, out);
        return out;
    }

    // ------------------------------------------------------------------------
    // 3. 自动声部进行（Auto Voice Leading）
    // ------------------------------------------------------------------------
    function generateVoicingCandidates(pcs, targetCount, centerPitch, prevSpan, minPitchFloor) {
        var uniquePcs = uniqueSortedNumbers(pcs.map(mod12));
        var m = uniquePcs.length;
        if (m === 0) return [];

        var cands = [];
        var minOct = Math.max(1, Math.floor((centerPitch - 22) / 12));
        var maxOct = Math.min(8, Math.floor((centerPitch + 16) / 12));
        var wantWide = prevSpan > 13;

        // 1. 生成全部转位循环的密集排列候选
        for (var rot = 0; rot < m; rot++) {
            for (var oct = minOct; oct <= maxOct; oct++) {
                var arr = [];
                var cur = oct * 12 + uniquePcs[rot];
                if (cur < minPitchFloor || cur > 108) continue;
                arr.push(cur);
                for (var step = 1; step < m; step++) {
                    var nextPc = uniquePcs[(rot + step) % m];
                    var delta = mod12(nextPc - mod12(cur));
                    if (delta === 0) delta = 12;
                    cur += delta;
                    arr.push(cur);
                }
                if (arr[arr.length - 1] <= 115 && arr[0] >= minPitchFloor) {
                    cands.push(arr);
                    // 若前一个和弦为开放/Drop2 宽度，额外生成 Drop 2 开放变体参与竞争
                    if (wantWide && m >= 3) {
                        var d2 = arr.slice();
                        d2[m - 2] -= 12;
                        d2.sort(function (a, b) { return a - b; });
                        if (d2[0] >= minPitchFloor) cands.push(d2);
                    }
                    if (wantWide && m >= 4) {
                        var d3 = arr.slice();
                        d3[m - 3] -= 12;
                        d3.sort(function (a, b) { return a - b; });
                        if (d3[0] >= minPitchFloor) cands.push(d3);
                    }
                }
            }
        }

        // 若原和弦有八度重复（targetCount > m），按需在底部补根音/低音八度
        if (targetCount > m && cands.length > 0) {
            var expanded = [];
            for (var i = 0; i < cands.length; i++) {
                var base = cands[i].slice();
                var pad = base[0] - 12;
                while (base.length < targetCount && pad >= minPitchFloor) {
                    base.unshift(pad);
                    pad -= 12;
                }
                if (base.length === targetCount) {
                    expanded.push(base);
                } else {
                    expanded.push(cands[i]);
                }
            }
            return expanded;
        }
        return cands;
    }

    function voiceLeadingCost(prevPitches, candPitches, anchorCenter) {
        var nPrev = prevPitches.length;
        var nCand = candPitches.length;
        var cost = 0;

        if (nPrev === nCand) {
            for (var i = 0; i < nCand; i++) {
                var diff = Math.abs(candPitches[i] - prevPitches[i]);
                cost += diff;
                if (diff === 0) cost -= 1.2; // 鼓励保持共同音
                if (diff > 5) cost += (diff - 5) * 1.4; // 惩罚大跳
            }
        } else {
            // 声部数量不同时使用双向最近距离
            for (var a = 0; a < nCand; a++) {
                var bestA = 99;
                for (var b = 0; b < nPrev; b++) {
                    var d = Math.abs(candPitches[a] - prevPitches[b]);
                    if (d < bestA) bestA = d;
                }
                cost += bestA;
                if (bestA === 0) cost -= 1.0;
            }
        }

        // 防止长进行音区漂移
        var meanCand = 0;
        for (var k = 0; k < nCand; k++) meanCand += candPitches[k];
        meanCand /= nCand;
        cost += Math.abs(meanCand - anchorCenter) * 0.28;

        // 惩罚低音区浑浊（低于 C3=48 且相邻音小于四度）
        if (nCand >= 2 && candPitches[0] < 48 && (candPitches[1] - candPitches[0]) < 5) {
            cost += 7.5;
        }

        // 惩罚外声部平行五八度
        if (nPrev >= 2 && nCand >= 2) {
            var prevOuter = mod12(prevPitches[nPrev - 1] - prevPitches[0]);
            var candOuter = mod12(candPitches[nCand - 1] - candPitches[0]);
            var topMove = candPitches[nCand - 1] - prevPitches[nPrev - 1];
            var botMove = candPitches[0] - prevPitches[0];
            if ((prevOuter === 0 || prevOuter === 7) && candOuter === prevOuter &&
                topMove !== 0 && (topMove * botMove > 0)) {
                cost += 4.5;
            }
        }

        return cost;
    }

    function pickBestVoiceLeading(prevPitches, targetPcs, targetCount, anchorCenter, minPitchFloor) {
        var prevSpan = prevPitches.length >= 2 ? (prevPitches[prevPitches.length - 1] - prevPitches[0]) : 10;
        var cands = generateVoicingCandidates(targetPcs, targetCount, anchorCenter, prevSpan, minPitchFloor);
        if (cands.length === 0) return null;

        var best = cands[0];
        var bestCost = 1e9;
        for (var i = 0; i < cands.length; i++) {
            var sc = voiceLeadingCost(prevPitches, cands[i], anchorCenter);
            if (sc < bestCost) {
                bestCost = sc;
                best = cands[i];
            }
        }
        return best;
    }

    function runAutoVoiceLeading(context, svc) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length < 2) {
            setStatus(svc, SomfRuntime.isZh() ? "需选中至少 2 个连续和弦" : "Select 2+ chords for Voice Leading");
            return;
        }

        var lockBass = !!(svc && svc.state && svc.state.harmonyLockBass);
        var firstNotes = clusters[0].notes;
        var prevUpper = lockBass && firstNotes.length >= 3
            ? firstNotes.slice(1).map(function (n) { return n.pitch; })
            : firstNotes.map(function (n) { return n.pitch; });

        var anchorCenter = 0;
        for (var u = 0; u < prevUpper.length; u++) anchorCenter += prevUpper[u];
        anchorCenter /= prevUpper.length;

        var totalMovedChords = 0;
        for (var i = 1; i < clusters.length; i++) {
            var cl = clusters[i];
            if (cl.notes.length < 2) continue;

            if (lockBass && cl.notes.length >= 3) {
                var bassPitch = cl.notes[0].pitch;
                var upperNotes = cl.notes.slice(1);
                var upperPcs = upperNotes.map(function (n) { return mod12(n.pitch); });
                var bestUpper = pickBestVoiceLeading(prevUpper, upperPcs, upperNotes.length, anchorCenter, bassPitch + 3);
                if (bestUpper) {
                    var combined = [bassPitch].concat(bestUpper);
                    applyPitchesToCluster(context, cl, combined);
                    prevUpper = bestUpper;
                    totalMovedChords++;
                }
            } else {
                var pcs = cl.notes.map(function (n) { return mod12(n.pitch); });
                var bestAll = pickBestVoiceLeading(prevUpper, pcs, cl.notes.length, anchorCenter, 28);
                if (bestAll) {
                    applyPitchesToCluster(context, cl, bestAll);
                    prevUpper = bestAll;
                    totalMovedChords++;
                }
            }
        }

        setStatus(svc, SomfRuntime.isZh()
            ? ("声部进行已优化 " + totalMovedChords + " 个和弦" + (lockBass ? " (锁低音)" : ""))
            : ("Voice-led " + totalMovedChords + " chords" + (lockBass ? " (Bass Locked)" : "")));
    }

    // ------------------------------------------------------------------------
    // 4. R&B / Jazz Voicing 构建引擎（含跨和弦自动平滑声部进行）
    // ------------------------------------------------------------------------
    function getStyleIntervals(family, styleIdx) {
        // 0: Neo-Soul / R&B (Bass Root + 色彩上结构 3-5-7-9 / 13)
        // 1: Jazz Rootless A (3-5-7-9)
        // 2: Jazz Rootless B (7-9-3-5)
        // 3: Shell + Color (R-3-7-9)
        // 4: Gospel / Quartal (四度叠置)
        if (styleIdx === 1) {
            if (family === "min")     return { bass: null, upper: [3, 7, 10, 2] };
            if (family === "dom")     return { bass: null, upper: [4, 9, 10, 2] };
            if (family === "halfdim") return { bass: null, upper: [3, 6, 10, 5] };
            if (family === "dim")     return { bass: null, upper: [3, 6, 9, 2] };
            if (family === "sus")     return { bass: null, upper: [5, 7, 10, 2] };
            if (family === "aug")     return { bass: null, upper: [4, 8, 11, 2] };
            return { bass: null, upper: [4, 7, 11, 2] };
        }
        if (styleIdx === 2) {
            if (family === "min")     return { bass: null, upper: [10, 2, 3, 7] };
            if (family === "dom")     return { bass: null, upper: [10, 2, 4, 9] };
            if (family === "halfdim") return { bass: null, upper: [10, 2, 3, 6] };
            if (family === "dim")     return { bass: null, upper: [9, 2, 3, 6] };
            if (family === "sus")     return { bass: null, upper: [10, 2, 5, 7] };
            if (family === "aug")     return { bass: null, upper: [11, 2, 4, 8] };
            return { bass: null, upper: [11, 2, 4, 7] };
        }
        if (styleIdx === 3) {
            if (family === "min")     return { bass: 0, upper: [3, 10, 2] };
            if (family === "dom")     return { bass: 0, upper: [4, 10, 9] };
            if (family === "halfdim") return { bass: 0, upper: [3, 6, 10] };
            if (family === "dim")     return { bass: 0, upper: [3, 6, 9] };
            if (family === "sus")     return { bass: 0, upper: [5, 10, 2] };
            if (family === "aug")     return { bass: 0, upper: [4, 8, 11] };
            return { bass: 0, upper: [4, 11, 2] };
        }
        if (styleIdx === 4) {
            if (family === "min")     return { bass: 0, upper: [5, 10, 3, 7] }; // Bill Evans So-What m11 四度叠置
            if (family === "dom")     return { bass: 0, upper: [10, 2, 4, 9] }; // Gospel 13
            if (family === "halfdim") return { bass: 0, upper: [6, 10, 2, 5] };
            if (family === "dim")     return { bass: 0, upper: [3, 6, 9, 2] };
            if (family === "sus")     return { bass: 0, upper: [7, 10, 2, 5] }; // Quartal 9sus4
            if (family === "aug")     return { bass: 0, upper: [4, 8, 11, 2] };
            return { bass: 0, upper: [7, 11, 4, 9] }; // Maj13 open gospel
        }
        // Default 0: Neo-Soul / R&B 9th
        if (family === "min")     return { bass: 0, upper: [3, 7, 10, 2] };
        if (family === "dom")     return { bass: 0, upper: [4, 10, 2, 9] };
        if (family === "halfdim") return { bass: 0, upper: [3, 6, 10, 5] };
        if (family === "dim")     return { bass: 0, upper: [3, 6, 9, 2] };
        if (family === "sus")     return { bass: 0, upper: [5, 7, 10, 2] };
        if (family === "aug")     return { bass: 0, upper: [4, 8, 11, 2] };
        return { bass: 0, upper: [4, 7, 11, 2] };
    }

    function placeBassPitch(pc, preferAround) {
        var target = (typeof preferAround === "number") ? preferAround : 43; // G2 左右温暖低音区
        var best = 36 + mod12(pc);
        var bestD = 999;
        for (var oct = 2; oct <= 4; oct++) {
            var cand = oct * 12 + mod12(pc);
            if (cand < 33 || cand > 55) continue;
            var d = Math.abs(cand - target);
            if (d < bestD) {
                bestD = d;
                best = cand;
            }
        }
        return best;
    }

    function buildVoicingForChord(rootPc, family, bassPcOverride, styleIdx, prevUpper, anchorCenter) {
        var spec = getStyleIntervals(family, styleIdx);
        var upperPcs = spec.upper.map(function (iv) { return mod12(rootPc + iv); });
        var bassPitch = null;
        if (spec.bass !== null) {
            var bPc = (typeof bassPcOverride === "number" && bassPcOverride >= 0)
                ? mod12(bassPcOverride)
                : mod12(rootPc + spec.bass);
            bassPitch = placeBassPitch(bPc, 43);
        }

        var floorPitch = (bassPitch !== null) ? (bassPitch + 5) : 48;
        var upperPitches;

        if (prevUpper && prevUpper.length > 0) {
            upperPitches = pickBestVoiceLeading(prevUpper, upperPcs, upperPcs.length, anchorCenter, floorPitch);
        } else {
            // 首和弦：按模板推荐顺序从温暖中音区展开（保留 Type A / Type B / Quartal 原始排列特征）
            var startBase = (bassPitch !== null) ? Math.max(floorPitch, 52) : 52;
            var cur = startBase + mod12(upperPcs[0] - mod12(startBase));
            if (cur > 62 && cur - 12 >= floorPitch) cur -= 12;
            if (cur < floorPitch) cur += 12;
            upperPitches = [cur];
            for (var i = 1; i < upperPcs.length; i++) {
                var d = mod12(upperPcs[i] - mod12(cur));
                if (d === 0) d = 12;
                cur += d;
                upperPitches.push(cur);
            }
        }

        var all = (bassPitch !== null) ? [bassPitch].concat(upperPitches) : upperPitches;
        return {
            pitches: uniqueSortedNumbers(all),
            upper: upperPitches
        };
    }

    function runRbJazzVoicing(context, svc) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) {
            setStatus(svc, SomfRuntime.isZh() ? "未找到可处理的音符" : "No notes found");
            return;
        }

        var styleIdx = svc && svc.state ? SomfRuntime.clampInt(svc.state.harmonyVoicingStyle, 0, 4, 0) : 0;
        var styleNamesZh = ["Neo-Soul", "Rootless A", "Rootless B", "Shell+色彩", "福音四度"];
        var styleNamesEn = ["Neo-Soul", "Rootless A", "Rootless B", "Shell+Color", "Quartal"];
        var prevUpper = null;
        var anchorCenter = 64;
        var lastChordName = "";

        for (var i = 0; i < clusters.length; i++) {
            var cl = clusters[i];
            var info = detectChord(cl.notes);
            lastChordName = info.displayName;
            var bassOverride = (info.bassPc !== info.root) ? info.bassPc : -1;
            var built = buildVoicingForChord(info.root, info.family, bassOverride, styleIdx, prevUpper, anchorCenter);
            applyPitchesToCluster(context, cl, built.pitches);
            prevUpper = built.upper;
            if (i === 0 && prevUpper && prevUpper.length > 0) {
                var s = 0;
                for (var k = 0; k < prevUpper.length; k++) s += prevUpper[k];
                anchorCenter = s / prevUpper.length;
            }
        }

        var label = SomfRuntime.isZh() ? styleNamesZh[styleIdx] : styleNamesEn[styleIdx];
        setStatus(svc, (clusters.length === 1 ? lastChordName : (clusters.length + (SomfRuntime.isZh() ? " 和弦" : " chords"))) + " -> " + label);
    }

    // ------------------------------------------------------------------------
    // 5. 智能张力音推荐与叠加（避让 Avoid Note）
    // ------------------------------------------------------------------------
    function chooseRecommendedTension(chordInfo, modeIdx, scaleInfo) {
        var root = chordInfo.root;
        var fam = chordInfo.family;
        var relPcs = chordInfo.pcs.map(function (pc) { return mod12(pc - root); });

        function inScale(iv) {
            if (!scaleInfo || !scaleInfo.mask) return true;
            return (scaleInfo.mask & (1 << mod12(root + iv))) !== 0;
        }

        var candidates = [];
        if (modeIdx === 1) {
            // Add 7th
            candidates = (fam === "maj" || fam === "aug") ? [11, 10]
                : (fam === "dim") ? [9, 10]
                : [10, 11];
        } else if (modeIdx === 2) {
            // Add 9th
            candidates = [2, 1, 3];
        } else if (modeIdx === 3) {
            // Add 11th / #11（大调/属和弦默认避开自然 4 音，改用 #11）
            candidates = (fam === "maj" || fam === "dom" || fam === "aug") ? [6, 5] : [5, 6];
        } else if (modeIdx === 4) {
            // Add 13th
            candidates = (fam === "halfdim") ? [8, 9] : [9, 8];
        } else if (modeIdx === 5) {
            // Altered tensions (b9 / #9 / #11 / b13)
            candidates = (fam === "dom") ? [1, 3, 6, 8] : [6, 8, 1, 3];
        } else {
            // 0: Auto Smart (Avoid-Safe)
            if (fam === "maj") {
                candidates = [11, 2, 6, 9]; // maj7 -> 9 -> #11 -> 13 (严格避开自然 11 音)
            } else if (fam === "min") {
                candidates = [10, 2, 5, 9]; // m7 -> 9 -> 11 -> 13
            } else if (fam === "dom") {
                candidates = [2, 9, 6, 8, 1]; // 9 -> 13 -> #11 -> b13 -> b9
            } else if (fam === "halfdim") {
                candidates = [5, 2, 8]; // 11 -> 9 -> b13
            } else if (fam === "sus") {
                candidates = [10, 2, 9]; // 7sus4 -> 9sus4 -> 13sus4
            } else if (fam === "dim") {
                candidates = [9, 2, 5];
            } else {
                candidates = [11, 2, 6];
            }
        }

        // 先找不在当前和弦中且在当前参考音阶内的首选张力
        var chosenIv = -1;
        for (var i = 0; i < candidates.length; i++) {
            var iv = candidates[i];
            if (!hasValue(relPcs, iv) && inScale(iv)) {
                chosenIv = iv;
                break;
            }
        }
        // 若音阶过滤无命中，退回到第一个尚未出现的目标张力
        if (chosenIv < 0) {
            for (var j = 0; j < candidates.length; j++) {
                if (!hasValue(relPcs, candidates[j])) {
                    chosenIv = candidates[j];
                    break;
                }
            }
        }
        if (chosenIv < 0) chosenIv = candidates[0];

        var ivNames = {
            1: "b9", 2: "9", 3: "#9", 5: "11", 6: "#11", 8: "b13", 9: "13", 10: "b7", 11: "maj7"
        };
        return {
            pc: mod12(root + chosenIv),
            interval: chosenIv,
            label: ivNames[chosenIv] || ("+" + chosenIv)
        };
    }

    function runAddTension(context, svc) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) {
            setStatus(svc, SomfRuntime.isZh() ? "未找到可叠加张力音的和弦" : "No chords found");
            return;
        }

        var modeIdx = svc && svc.state ? SomfRuntime.clampInt(svc.state.harmonyTensionMode, 0, 5, 0) : 0;
        var scaleInfo = readActiveScaleMask(context, svc);
        var addedCount = 0;
        var lastDesc = "";

        for (var i = 0; i < clusters.length; i++) {
            var cl = clusters[i];
            var info = detectChord(cl.notes);
            var tension = chooseRecommendedTension(info, modeIdx, scaleInfo);
            var topPitch = cl.notes[cl.notes.length - 1].pitch;

            // 将张力音放在高音声部上方最近且不撞音的位置（高八度内）
            var targetPitch = topPitch + mod12(tension.pc - mod12(topPitch));
            if (targetPitch <= topPitch) targetPitch += 12;
            // 若过高（> C6 = 84），改为插入到顶音下方但高于最低音
            if (targetPitch > 86 && targetPitch - 12 > cl.notes[0].pitch + 4) {
                targetPitch -= 12;
            }
            var existingPitches = cl.notes.map(function (n) { return n.pitch; });
            if (!hasValue(existingPitches, targetPitch) && targetPitch >= 24 && targetPitch <= 120) {
                insertNewNote(
                    context,
                    cl.region || context.activeRegion,
                    targetPitch,
                    cl.avgVelocity * 0.88,
                    cl.anchorStart,
                    cl.avgLength
                );
                addedCount++;
                lastDesc = info.displayName + " +" + tension.label + " (" + pitchName(targetPitch) + ")";
            }
        }

        setStatus(svc, addedCount === 1
            ? lastDesc
            : (SomfRuntime.isZh() ? ("已为 " + addedCount + " 个和弦叠加张力音") : ("Added tension to " + addedCount + " chords")));
    }

    // ------------------------------------------------------------------------
    // 6. Slash Chord 斜杠低音与低音八度加倍
    // ------------------------------------------------------------------------
    function pickSlashBassPc(chordInfo, nextChordInfo, prevBassPitch, slashMode) {
        var r = chordInfo.root;
        var fam = chordInfo.family;
        var thirdIv = (fam === "min" || fam === "dim" || fam === "halfdim") ? 3 : (fam === "sus" ? 5 : 4);
        var fifthIv = (fam === "dim" || fam === "halfdim") ? 6 : (fam === "aug" ? 8 : 7);
        var seventhIv = (fam === "maj" || fam === "aug") ? 11 : (fam === "dim" ? 9 : 10);

        if (slashMode >= 5 && slashMode <= 16) {
            return mod12(slashMode - 5); // 固定音名 C..B
        }
        if (slashMode === 1) return mod12(r + thirdIv);
        if (slashMode === 2) return mod12(r + fifthIv);
        if (slashMode === 3) return mod12(r + seventhIv);
        if (slashMode === 4) return mod12(r + 2); // 经典 R&B /9 如 F/G

        // 0: Auto Step Bass（自动级进低音进行）
        var pool = [mod12(r + thirdIv), mod12(r + fifthIv), mod12(r + seventhIv)];
        if (nextChordInfo) {
            var bestPc = pool[0];
            var bestDist = 99;
            for (var i = 0; i < pool.length; i++) {
                var d = mod12(nextChordInfo.root - pool[i]);
                if (d > 6) d = 12 - d;
                // 优先与下一个和弦根音相差 1~2 半音的平滑导音/经过低音（如 C -> G/B -> Am）
                if (d > 0 && d < bestDist) {
                    bestDist = d;
                    bestPc = pool[i];
                }
            }
            if (bestDist <= 2) return bestPc;
        }
        if (typeof prevBassPitch === "number") {
            var prevPc = mod12(prevBassPitch);
            var nearPc = pool[0];
            var nearD = 99;
            for (var j = 0; j < pool.length; j++) {
                var dj = mod12(pool[j] - prevPc);
                if (dj > 6) dj = 12 - dj;
                if (dj < nearD) {
                    nearD = dj;
                    nearPc = pool[j];
                }
            }
            return nearPc;
        }
        return pool[0]; // 单和弦默认第一转位三音低音
    }

    function runApplySlashBass(context, svc) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) {
            setStatus(svc, SomfRuntime.isZh() ? "未找到可处理的和弦" : "No chords found");
            return;
        }

        var slashMode = svc && svc.state ? SomfRuntime.clampInt(svc.state.harmonySlashMode, 0, 16, 0) : 0;
        var infos = clusters.map(function (c) { return detectChord(c.notes); });
        var prevBass = null;
        var applied = 0;
        var lastLabel = "";

        for (var i = 0; i < clusters.length; i++) {
            var cl = clusters[i];
            var curInfo = infos[i];
            var nextInfo = (i + 1 < infos.length) ? infos[i + 1] : null;
            var bassPc = pickSlashBassPc(curInfo, nextInfo, prevBass, slashMode);

            var lowestExisting = cl.notes[0].pitch;
            // 将 Slash 低音放到当前和弦最低音下方 5~16 半音（C2–G3 温暖低音区）
            var targetPitch = lowestExisting - mod12(lowestExisting - bassPc);
            if (targetPitch >= lowestExisting - 2) targetPitch -= 12;
            while (targetPitch > 55 && targetPitch - 12 >= 33) targetPitch -= 12;
            if (targetPitch < 24) targetPitch += 12;

            var existingPitches = cl.notes.map(function (n) { return n.pitch; });
            if (!hasValue(existingPitches, targetPitch)) {
                insertNewNote(
                    context,
                    cl.region || context.activeRegion,
                    targetPitch,
                    cl.avgVelocity * 0.94,
                    cl.anchorStart,
                    cl.avgLength
                );
                applied++;
            }
            prevBass = targetPitch;
            lastLabel = pcName(curInfo.root) + curInfo.suffix + "/" + pcName(bassPc);
        }

        setStatus(svc, applied === 1
            ? ("Slash: " + lastLabel)
            : (SomfRuntime.isZh() ? ("已为 " + applied + " 个和弦写入 Slash 低音") : ("Applied Slash bass to " + applied + " chords")));
    }

    function runDoubleBass(context, svc) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) return;

        var count = 0;
        for (var i = 0; i < clusters.length; i++) {
            var cl = clusters[i];
            var low = cl.notes[0].pitch;
            var sub = low - 12;
            if (sub < 24) continue;
            var existingPitches = cl.notes.map(function (n) { return n.pitch; });
            if (!hasValue(existingPitches, sub)) {
                insertNewNote(
                    context,
                    cl.region || context.activeRegion,
                    sub,
                    cl.avgVelocity * 0.92,
                    cl.anchorStart,
                    cl.avgLength
                );
                count++;
            }
        }
        setStatus(svc, SomfRuntime.isZh()
            ? ("已为 " + count + " 个和弦加倍低八度")
            : ("Doubled bass octave on " + count + " chords"));
    }

    // ------------------------------------------------------------------------
    // 7. 读取宿主和弦选择器当前和弦并重配选中和弦
    // ------------------------------------------------------------------------
    function cleanChordString(raw) {
        if (!raw) return "";
        var s = String(raw);
        s = s.replace(/<flat\s*\/?>/gi, "b");
        s = s.replace(/<sharp\s*\/?>/gi, "#");
        s = s.replace(/<[^>]*>/g, "");
        s = s.replace(/\u266D/g, "b").replace(/\u266F/g, "#");
        s = s.replace(/\u00B0/g, "dim").replace(/[\u00F8\u00D8]/g, "m7b5").replace(/[\u0394\u25B3]/g, "maj7");
        return s.replace(/^\s+|\s+$/g, "");
    }

    function parseChordSymbol(raw) {
        var clean = cleanChordString(raw);
        if (!clean || clean === "X" || clean === "-" || clean === "N.C.") return null;
        var baseMap = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11 };
        var ch = clean.charAt(0).toUpperCase();
        if (baseMap[ch] === undefined) return null;
        var root = baseMap[ch];
        var idx = 1;
        if (idx < clean.length) {
            if (clean.charAt(idx) === "#") { root = mod12(root + 1); idx++; }
            else if (clean.charAt(idx) === "b") { root = mod12(root - 1); idx++; }
        }
        var rest = clean.slice(idx);
        var bassPc = -1;
        var slashIdx = rest.indexOf("/");
        if (slashIdx >= 0) {
            var bStr = rest.slice(slashIdx + 1);
            rest = rest.slice(0, slashIdx);
            if (bStr.length > 0) {
                var bch = bStr.charAt(0).toUpperCase();
                if (baseMap[bch] !== undefined) {
                    bassPc = baseMap[bch];
                    if (bStr.length > 1) {
                        if (bStr.charAt(1) === "#") bassPc = mod12(bassPc + 1);
                        else if (bStr.charAt(1) === "b") bassPc = mod12(bassPc - 1);
                    }
                }
            }
        }
        var low = rest.toLowerCase();
        var fam = "maj";
        if (low.indexOf("m7b5") >= 0 || low.indexOf("min7b5") >= 0) fam = "halfdim";
        else if (low.indexOf("dim") === 0) fam = "dim";
        else if (low.indexOf("aug") === 0 || low.indexOf("+") === 0) fam = "aug";
        else if (low.indexOf("sus") >= 0) fam = "sus";
        else if (low.indexOf("maj") === 0) fam = "maj";
        else if (low.indexOf("min") === 0 || (rest.length > 0 && rest.charAt(0) === "m")) fam = "min";
        else if (low.indexOf("7") >= 0 || low.indexOf("9") >= 0 || low.indexOf("13") >= 0) fam = "dom";

        return { root: root, bassPc: bassPc, family: fam, clean: clean };
    }

    function readHostChordSymbol() {
        if (!Host || !Host.Objects || !Host.Objects.getObjectByUrl) return null;
        var urls = [
            "studioapp/DocumentManager/ActiveDocument/EditEnvironment/AddIns/Chord Selector/inspector/ChordSelector",
            "studioapp/DocumentManager/ActiveDocument/EditEnvironment/AddIns/Chord Selector/inspector/ChordEvent/ChordSelector",
            "studioapp/DocumentManager/ActiveDocument/EditEnvironment/MainEditor/EventInspector/ChordSelector",
            "studioapp/DocumentManager/ActiveDocument/EditEnvironment/MainEditor/CurrentChord/EventInfo/ChordSelector",
            "studioapp/DocumentManager/ActiveDocument/TrackList/CurrentChord/EventInfo/ChordSelector"
        ];
        for (var i = 0; i < urls.length; i++) {
            try {
                var obj = Host.Objects.getObjectByUrl(urls[i]);
                if (!obj) continue;
                var p = obj.findParameter ? obj.findParameter("chord") : (obj.paramList && obj.paramList.find ? obj.paramList.find("chord") : null);
                if (!p) continue;
                var raw = (typeof p.string === "string" && p.string.length > 0) ? p.string : (p.value !== undefined && p.value !== null ? String(p.value) : "");
                var parsed = parseChordSymbol(raw);
                if (parsed) return parsed;
            } catch (e) {}
        }
        return null;
    }

    function runApplyChordFromSelector(context, svc) {
        var parsed = readHostChordSymbol();
        if (!parsed) {
            setStatus(svc, SomfRuntime.isZh() ? "未读取到宿主和弦选择器当前和弦" : "No active chord in Chord Selector");
            return;
        }
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) {
            setStatus(svc, SomfRuntime.isZh() ? "请先在钢琴卷帘选中目标和弦/音符" : "Select target note(s) in Piano Roll");
            return;
        }

        var styleIdx = svc && svc.state ? SomfRuntime.clampInt(svc.state.harmonyVoicingStyle, 0, 4, 0) : 0;
        var prevUpper = null;
        for (var i = 0; i < clusters.length; i++) {
            var built = buildVoicingForChord(parsed.root, parsed.family, parsed.bassPc, styleIdx, prevUpper, 64);
            applyPitchesToCluster(context, clusters[i], built.pitches);
            prevUpper = built.upper;
        }
        setStatus(svc, (SomfRuntime.isZh() ? "已按和弦选择器重配: " : "Revoiced to: ") + parsed.clean);
    }

    // ------------------------------------------------------------------------
    // 批量簇变换通用执行器
    // ------------------------------------------------------------------------
    function runPerClusterTransform(context, svc, labelZh, labelEn, transformFn) {
        var notes = collectNotes(context);
        var clusters = clusterNotesIntoChords(notes, getTolerance(svc));
        if (clusters.length === 0) {
            setStatus(svc, SomfRuntime.isZh() ? "未找到可处理的和弦音符" : "No chord notes found");
            return;
        }

        var changed = 0;
        var lastChord = "";
        for (var i = 0; i < clusters.length; i++) {
            var cl = clusters[i];
            var res = transformFn(cl);
            if (!res) continue;
            var pitches = Array.isArray(res) ? res : res.pitches;
            if (pitches && pitches.length > 0) {
                applyPitchesToCluster(context, cl, pitches);
                changed++;
                if (res.chord && res.chord.displayName) {
                    lastChord = res.chord.displayName;
                } else {
                    lastChord = detectChord(cl.notes).displayName;
                }
            }
        }

        var opLabel = SomfRuntime.isZh() ? labelZh : labelEn;
        if (changed === 0) {
            setStatus(svc, SomfRuntime.isZh() ? (opLabel + "：需选中含 2~3 个以上音的和弦") : (opLabel + ": select a chord (2-3+ notes)"));
        } else if (changed === 1 && lastChord) {
            setStatus(svc, lastChord + " -> " + opLabel);
        } else {
            setStatus(svc, opLabel + " (" + changed + (SomfRuntime.isZh() ? " 个和弦)" : " chords)"));
        }
    }

    function guardModEnabled(svc) {
        if (!SomfRuntime.isModEnabled(MOD_ID)) {
            setStatus(svc, SomfRuntime.isZh() ? "和声助手 Pro 已在设置中关闭" : "Harmony Pro is disabled in Options");
            return false;
        }
        return true;
    }

    // ------------------------------------------------------------------------
    // 导出内部纯算法引擎供离线自检 / 其他 Mod 联动复用
    // ------------------------------------------------------------------------
    SomfRuntime.harmonyProEngine = {
        clusterNotesIntoChords: clusterNotesIntoChords,
        detectChord: detectChord,
        invertClusterUp: invertClusterUp,
        invertClusterDown: invertClusterDown,
        resetClusterToRootPosition: resetClusterToRootPosition,
        applyDropVoicing: applyDropVoicing,
        applyCloseVoicingKeepTop: applyCloseVoicingKeepTop,
        applyOpenSpreadVoicing: applyOpenSpreadVoicing,
        pickBestVoiceLeading: pickBestVoiceLeading,
        buildVoicingForChord: buildVoicingForChord,
        chooseRecommendedTension: chooseRecommendedTension,
        pickSlashBassPc: pickSlashBassPc,
        parseChordSymbol: parseChordSymbol
    };

    // ------------------------------------------------------------------------
    // 注册 Mod（零核心代码入侵）
    // ------------------------------------------------------------------------
    SomfRuntime.registerMod({
        id: MOD_ID,
        name: "Harmony Assistant Pro",
        localizedNameZh: "和声编配助手 Pro",
        defaultState: {
            harmonyVoicingStyle: 0,
            harmonyTensionMode: 0,
            harmonySlashMode: 0,
            harmonyClusterTol: 1,
            harmonyLockBass: false,
            harmonyStatusText: ""
        },

        onLoadState: function (kv, svc) {
            if (kv.harmony_voicing_style !== undefined) {
                svc.state.harmonyVoicingStyle = SomfRuntime.clampInt(kv.harmony_voicing_style, 0, 4, 0);
            }
            if (kv.harmony_tension_mode !== undefined) {
                svc.state.harmonyTensionMode = SomfRuntime.clampInt(kv.harmony_tension_mode, 0, 5, 0);
            }
            if (kv.harmony_slash_mode !== undefined) {
                svc.state.harmonySlashMode = SomfRuntime.clampInt(kv.harmony_slash_mode, 0, 16, 0);
            }
            if (kv.harmony_cluster_tol !== undefined) {
                svc.state.harmonyClusterTol = SomfRuntime.clampInt(kv.harmony_cluster_tol, 0, 3, 1);
            }
            if (kv.harmony_lock_bass !== undefined) {
                svc.state.harmonyLockBass = SomfRuntime.parseBool(kv.harmony_lock_bass, false);
            }
        },

        onSerializeState: function (svc) {
            return {
                harmony_voicing_style: svc.state.harmonyVoicingStyle,
                harmony_tension_mode: svc.state.harmonyTensionMode,
                harmony_slash_mode: svc.state.harmonySlashMode,
                harmony_cluster_tol: svc.state.harmonyClusterTol,
                harmony_lock_bass: svc.state.harmonyLockBass ? 1 : 0
            };
        },

        onInit: function (svc) {
            var zh = SomfRuntime.isZh();
            var store = {};
            svc.modStore.harmony = store;

            var styleList = zh
                ? ["Neo-Soul / R&B 九和弦", "爵士无根 A (3-5-7-9)", "爵士无根 B (7-9-3-5)", "精简色彩 (根-3-7-9)", "福音 / 四度叠置"]
                : ["Neo-Soul / R&B 9th", "Jazz Rootless A (3-5-7-9)", "Jazz Rootless B (7-9-3-5)", "Shell + Color (R-3-7-9)", "Gospel / Quartal"];
            store.voicingStyleParam = svc.paramList.addList("harmonyVoicingStyle");
            for (var s = 0; s < styleList.length; s++) store.voicingStyleParam.appendString(styleList[s]);
            store.voicingStyleParam.default = 0;
            store.voicingStyleParam.value = svc.state.harmonyVoicingStyle;
            svc.bindParam("harmonyVoicingStyle", function (param) {
                svc.state.harmonyVoicingStyle = SomfRuntime.clampInt(param.value, 0, 4, 0);
                svc.persistState(true);
            });

            var tensionList = zh
                ? ["智能避让推荐", "叠加 7 音 (maj7/b7)", "叠加 9 音 (add9)", "叠加 11 / #11 音", "叠加 13 音 (6/13)", "变化张力 (b9/#9/#11/b13)"]
                : ["Auto Smart (Avoid-Safe)", "Add 7th (maj7/b7)", "Add 9th (add9)", "Add 11th / #11", "Add 13th (6/13)", "Altered (b9/#9/#11/b13)"];
            store.tensionModeParam = svc.paramList.addList("harmonyTensionMode");
            for (var t = 0; t < tensionList.length; t++) store.tensionModeParam.appendString(tensionList[t]);
            store.tensionModeParam.default = 0;
            store.tensionModeParam.value = svc.state.harmonyTensionMode;
            svc.bindParam("harmonyTensionMode", function (param) {
                svc.state.harmonyTensionMode = SomfRuntime.clampInt(param.value, 0, 5, 0);
                svc.persistState(true);
            });

            var slashList = zh
                ? ["自动级进低音", "三音低音 (/3)", "五音低音 (/5)", "七音低音 (/7)", "九音低音 (/9)"]
                : ["Auto Step Bass", "3rd in Bass (/3)", "5th in Bass (/5)", "7th in Bass (/7)", "9th in Bass (/9)"];
            for (var pc = 0; pc < 12; pc++) {
                slashList.push("/" + kMusicalNames[pc]);
            }
            store.slashModeParam = svc.paramList.addList("harmonySlashMode");
            for (var sl = 0; sl < slashList.length; sl++) store.slashModeParam.appendString(slashList[sl]);
            store.slashModeParam.default = 0;
            store.slashModeParam.value = svc.state.harmonySlashMode;
            svc.bindParam("harmonySlashMode", function (param) {
                svc.state.harmonySlashMode = SomfRuntime.clampInt(param.value, 0, 16, 0);
                svc.persistState(true);
            });

            var tolList = zh
                ? ["严格对齐 (1/128 拍)", "标准聚簇 (1/64 拍)", "微扫弦容差 (1/32 拍)", "宽扫弦容差 (1/16 拍)"]
                : ["Strict (1/128 Beat)", "Normal (1/64 Beat)", "Strum (1/32 Beat)", "Wide (1/16 Beat)"];
            store.clusterTolParam = svc.paramList.addList("harmonyClusterTol");
            for (var tl = 0; tl < tolList.length; tl++) store.clusterTolParam.appendString(tolList[tl]);
            store.clusterTolParam.default = 1;
            store.clusterTolParam.value = svc.state.harmonyClusterTol;
            svc.bindParam("harmonyClusterTol", function (param) {
                svc.state.harmonyClusterTol = SomfRuntime.clampInt(param.value, 0, 3, 1);
                svc.persistState(true);
            });

            store.lockBassParam = svc.paramList.addParam("harmonyLockBass");
            store.lockBassParam.default = false;
            store.lockBassParam.value = !!svc.state.harmonyLockBass;
            svc.bindParam("harmonyLockBass", function (param) {
                svc.state.harmonyLockBass = !!param.value;
                svc.persistState(true);
            });

            store.statusParam = svc.paramList.addString("harmonyStatusText");
            store.statusParam.value = zh ? "选中音符后点击或按快捷键" : "Select notes & click or press hotkey";
        },

        onSyncParams: function (svc) {
            var store = svc.modStore.harmony;
            if (!store) return;
            if (store.voicingStyleParam) store.voicingStyleParam.value = svc.state.harmonyVoicingStyle;
            if (store.tensionModeParam) store.tensionModeParam.value = svc.state.harmonyTensionMode;
            if (store.slashModeParam) store.slashModeParam.value = svc.state.harmonySlashMode;
            if (store.clusterTolParam) store.clusterTolParam.value = svc.state.harmonyClusterTol;
            if (store.lockBassParam) store.lockBassParam.value = !!svc.state.harmonyLockBass;
        },

        commands: {
            "harmony-pro:invert-up": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "向上转位", "Invert Up", invertClusterUp);
            },
            "harmony-pro:invert-down": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "向下转位", "Invert Down", invertClusterDown);
            },
            "harmony-pro:root-position": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "密集原位", "Root Pos", resetClusterToRootPosition);
            },
            "harmony-pro:drop-2": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "Drop 2", "Drop 2", function (cl) {
                    return applyDropVoicing(cl, [2]);
                });
            },
            "harmony-pro:drop-3": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "Drop 3", "Drop 3", function (cl) {
                    return applyDropVoicing(cl, [3]);
                });
            },
            "harmony-pro:drop-2-4": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "Drop 2&4", "Drop 2&4", function (cl) {
                    return applyDropVoicing(cl, [2, 4]);
                });
            },
            "harmony-pro:open-voicing": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "开放排列", "Open Voicing", applyOpenSpreadVoicing);
            },
            "harmony-pro:close-voicing": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runPerClusterTransform(context, svc, "密集排列", "Close Voicing", applyCloseVoicingKeepTop);
            },
            "harmony-pro:voice-leading": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runAutoVoiceLeading(context, svc);
            },
            "harmony-pro:rb-jazz-voicing": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runRbJazzVoicing(context, svc);
            },
            "harmony-pro:add-tension": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runAddTension(context, svc);
            },
            "harmony-pro:apply-slash-bass": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runApplySlashBass(context, svc);
            },
            "harmony-pro:double-bass": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runDoubleBass(context, svc);
            },
            "harmony-pro:apply-chord-selector": function (svc, context) {
                if (!guardModEnabled(svc)) return;
                runApplyChordFromSelector(context, svc);
            }
        }
    });
})();
