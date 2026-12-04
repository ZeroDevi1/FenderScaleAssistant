include_file("resource://{main}/sdk/cclapp.js");

var kPackageId = "fenderscaleassistant.scaleassistant";
var kRetainedThemeId = kPackageId + ".retained";
var kObjectName = "FenderScaleAssistant";
var kStateFileUrl = "local://$APPSETTINGS/FenderScaleAssistant.state";
var kHostSettingsUrl = "local://$APPSETTINGS/Studio Pro.settings";
var kCurrentStateSchema = 5;

var kRootNames = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"];
var kSharpNotes = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"];
var kFlatNotes = ["C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"];
// 通用乐理友好拼写（优先常用降号：Eb / Bb / Ab / Db，避免尴尬的 D# / A# 大三和弦）
var kMusicalNotes = ["C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"];

// 五度循环标准顺时针顺序（0=C, 1=G, 2=D, ..., 11=F）
var kCofOrder = [0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5];
var kCofMajNames = ["C", "G", "D", "A", "E", "B", "F#", "Db", "Ab", "Eb", "Bb", "F"];
var kCofMinNames = ["Am", "Em", "Bm", "F#m", "C#m", "G#m", "Ebm", "Bbm", "Fm", "Cm", "Gm", "Dm"];
var kPcToCofIndex = [0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5];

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

var kProgSlotCount = 24;
var kProxSlotCount = 26; // 4 层同心弧：内圈 5 + 次内 6 + 中外 7 + 外圈 8
var kCofWheelCount = 12; // 外圈 12 大调 + 内圈 12 关系小调
var kCofDiaCount = 7;    // 右侧调内 7 和弦速选（随大小调动态切换级数）
var kColorCardCount = 12; // 色彩和声工作台 4×3 极简和弦垫
var kInferredScaleCount = 3; // 智能推算调式一键同步按钮数量

var g_serviceInstance = null;
var g_isChineseUI = false;

function logConsole(message) {
    try {
        if (Host && Host.Console) {
            Host.Console.writeLine("[FenderScaleAssistant] " + message);
        }
    } catch (e) {
    }
}

function hasCjk(text) {
    return typeof text === "string" && /[\u4e00-\u9fff]/.test(text);
}

function detectChineseUI() {
    try {
        if (Host && Host.Settings && Host.Settings.getAttributes) {
            var groups = ["Application", "General", "Localization"];
            for (var i = 0; i < groups.length; i++) {
                var attrs = Host.Settings.getAttributes(groups[i]);
                if (!attrs || !attrs.getAttribute) continue;
                var lang = attrs.getAttribute("language") || attrs.getAttribute("Language") || attrs.getAttribute("locale");
                if (lang) {
                    var lower = String(lang).toLowerCase();
                    if (lower.indexOf("zh") >= 0 || lower.indexOf("chinese") >= 0) {
                        return true;
                    }
                    if (lower.indexOf("en") === 0 || lower.indexOf("english") >= 0) {
                        return false;
                    }
                }
            }
        }
    } catch (e) {
    }

    try {
        if (typeof JSTRANSLATE === "function") {
            if (hasCjk(JSTRANSLATE("Reset")) || hasCjk(JSTRANSLATE("Close")) || hasCjk(JSTRANSLATE("Cancel"))) {
                return true;
            }
        }
    } catch (e) {
    }

    try {
        var url = Host.Url(kHostSettingsUrl);
        if (Host.IO.File(url).exists()) {
            var reader = Host.IO.openTextFile(url);
            if (reader) {
                try {
                    var foundZhHint = false;
                    while (!reader.endOfStream) {
                        var line = reader.readLine();
                        if (!line) continue;
                        var m = line.match(/language="([^"]+)"/i);
                        if (m && m[1]) {
                            var lv = m[1].toLowerCase();
                            if (lv.indexOf("zh") >= 0 || lv.indexOf("chinese") >= 0) {
                                return true;
                            }
                            return false;
                        }
                        if (line.indexOf("languageRevision-zh=") >= 0 || line.indexOf("accepted-zh=") >= 0) {
                            foundZhHint = true;
                        }
                    }
                    if (foundZhHint) {
                        return true;
                    }
                } finally {
                    reader.close();
                }
            }
        }
    } catch (e) {
    }

    return false;
}

function clampInt(val, minVal, maxVal, fallback) {
    var n = parseInt(val, 10);
    if (isNaN(n) || n < minVal || n > maxVal) return fallback;
    return n;
}

function mod12(v) {
    var r = v % 12;
    return r < 0 ? (r + 12) : r;
}

function popcount12(mask) {
    var n = 0;
    var m = mask & 0x0FFF;
    while (m) {
        n += (m & 1);
        m >>= 1;
    }
    return n;
}

function intervalsToMask(rootPc, intervals) {
    var mask = 0;
    for (var i = 0; i < intervals.length; i++) {
        mask |= (1 << mod12(rootPc + intervals[i]));
    }
    return mask;
}

function maskToNoteList(mask, useFlat) {
    var out = [];
    for (var i = 0; i < 12; i++) {
        if (mask & (1 << i)) {
            out.push(useFlat ? kFlatNotes[i] : kMusicalNotes[i]);
        }
    }
    return out.join(", ");
}

// 计算两个和弦音高集合之间的最小半音声部移动距离
function voiceLeadingDistance(maskA, maskB) {
    var notesA = [];
    var notesB = [];
    for (var i = 0; i < 12; i++) {
        if (maskA & (1 << i)) notesA.push(i);
        if (maskB & (1 << i)) notesB.push(i);
    }
    if (notesA.length === 0 || notesB.length === 0) return 12;
    var total = 0;
    for (var a = 0; a < notesA.length; a++) {
        var best = 6;
        for (var b = 0; b < notesB.length; b++) {
            var d = Math.abs(notesA[a] - notesB[b]);
            if (d > 6) d = 12 - d;
            if (d < best) best = d;
        }
        total += best;
    }
    return total;
}

function presetMaskForIndex(idx) {
    var i = clampInt(idx, 0, kScalePresets.length - 1, 0);
    return kScalePresets[i].mask;
}

function preferFlatsForKey(rootPc, isMinor) {
    var r = mod12(rootPc);
    if (isMinor) {
        return (r === 2 || r === 7 || r === 0 || r === 5 || r === 10 || r === 3 || r === 8);
    }
    return (r === 5 || r === 10 || r === 3 || r === 8 || r === 1 || r === 6);
}

function noteName(pc, useFlat) {
    var r = mod12(pc);
    return useFlat ? kFlatNotes[r] : kSharpNotes[r];
}

function musicalNoteName(pc, preferFlat) {
    var r = mod12(pc);
    return preferFlat ? kFlatNotes[r] : kMusicalNotes[r];
}

function buildChord(rootPc, offset, suffix, useFlat, bassOffset) {
    var name = noteName(rootPc + offset, useFlat) + (suffix || "");
    if (typeof bassOffset === "number") {
        name += "/" + noteName(rootPc + bassOffset, useFlat);
    }
    return name;
}

function cleanHostChordText(raw) {
    if (!raw) return "";
    var s = String(raw);
    s = s.replace(/<flat\s*\/?>/gi, "b");
    s = s.replace(/<sharp\s*\/?>/gi, "#");
    s = s.replace(/<[^>]*>/g, "");
    s = s.replace(/\u266D/g, "b");
    s = s.replace(/\u266F/g, "#");
    s = s.replace(/\u00B0/g, "dim");
    s = s.replace(/[\u00F8\u00D8]/g, "m7b5");
    s = s.replace(/[\u0394\u25B3]/g, "maj7");
    return s.replace(/^\s+|\s+$/g, "");
}

function parseChordFull(rawText) {
    var clean = cleanHostChordText(rawText);
    if (!clean || clean === "X" || clean === "-" || clean === "N.C.") {
        return null;
    }
    var ch = clean.charAt(0).toUpperCase();
    var baseMap = { C: 0, D: 2, E: 4, F: 5, G: 7, A: 9, B: 11 };
    if (baseMap[ch] === undefined) {
        return null;
    }
    var pc = baseMap[ch];
    var idx = 1;
    if (idx < clean.length) {
        var acc = clean.charAt(idx);
        if (acc === "#") {
            pc = mod12(pc + 1);
            idx++;
        } else if (acc === "b") {
            pc = mod12(pc - 1);
            idx++;
        }
    }
    var rest = clean.slice(idx);
    var bassPc = -1;
    var slashIdx = rest.indexOf("/");
    if (slashIdx >= 0) {
        var bassStr = rest.slice(slashIdx + 1);
        rest = rest.slice(0, slashIdx);
        if (bassStr.length > 0) {
            var bch = bassStr.charAt(0).toUpperCase();
            if (baseMap[bch] !== undefined) {
                bassPc = baseMap[bch];
                if (bassStr.length > 1) {
                    if (bassStr.charAt(1) === "#") bassPc = mod12(bassPc + 1);
                    else if (bassStr.charAt(1) === "b") bassPc = mod12(bassPc - 1);
                }
            }
        }
    }

    var lower = rest.toLowerCase();
    var quality = "maj";
    var intervals = [0, 4, 7];

    if (lower === "5") {
        quality = "5th";
        intervals = [0, 7];
    } else if (lower.indexOf("dim") === 0) {
        quality = "dim";
        intervals = (lower.indexOf("7") >= 0) ? [0, 3, 6, 9] : [0, 3, 6];
    } else if (lower.indexOf("aug") === 0 || lower.indexOf("+") === 0) {
        quality = "aug";
        intervals = [0, 4, 8];
    } else if (lower.indexOf("sus2") >= 0) {
        quality = "sus2";
        intervals = [0, 2, 7];
    } else if (lower.indexOf("sus4") >= 0 || lower.indexOf("sus") >= 0) {
        quality = "sus4";
        intervals = [0, 5, 7];
    } else if (lower.indexOf("maj") === 0) {
        quality = "maj";
        intervals = [0, 4, 7];
    } else if (lower.indexOf("min") === 0 || (rest.length > 0 && rest.charAt(0) === "m")) {
        quality = "min";
        intervals = (lower.indexOf("b5") >= 0) ? [0, 3, 6] : [0, 3, 7];
    }

    if (lower.indexOf("maj7") >= 0 || lower.indexOf("j7") >= 0) {
        intervals.push(11);
    } else if (lower.indexOf("7") >= 0 && quality !== "dim") {
        intervals.push(10);
    }
    if (lower.indexOf("6") >= 0) intervals.push(9);
    if (lower.indexOf("b9") >= 0) intervals.push(1);
    else if (lower.indexOf("#9") >= 0) intervals.push(3);
    else if (lower.indexOf("9") >= 0 || lower.indexOf("add2") >= 0) intervals.push(2);
    if (lower.indexOf("#11") >= 0) intervals.push(6);
    else if (lower.indexOf("11") >= 0) intervals.push(5);
    if (lower.indexOf("b13") >= 0) intervals.push(8);
    else if (lower.indexOf("13") >= 0) intervals.push(9);

    var mask = intervalsToMask(pc, intervals);
    if (bassPc >= 0) {
        mask |= (1 << bassPc);
    }

    return {
        root: pc,
        quality: quality,
        isMinor: (quality === "min" || quality === "dim"),
        isDom7: (quality === "maj" && lower.indexOf("7") >= 0 && lower.indexOf("maj7") < 0),
        mask: mask,
        clean: clean
    };
}

function findHostChordParam() {
    if (!Host || !Host.Objects) {
        return null;
    }
    var urls = [
        "studioapp/DocumentManager/ActiveDocument/EditEnvironment/AddIns/Chord Selector/inspector/ChordSelector",
        "studioapp/DocumentManager/ActiveDocument/EditEnvironment/AddIns/Chord Selector/inspector/ChordEvent/ChordSelector",
        "studioapp/DocumentManager/ActiveDocument/EditEnvironment/MainEditor/EventInspector/ChordSelector",
        "studioapp/DocumentManager/ActiveDocument/EditEnvironment/MainEditor/EventInspector/ChordEvent/ChordSelector",
        "studioapp/DocumentManager/ActiveDocument/EditEnvironment/MainEditor/CurrentChord/EventInfo/ChordSelector",
        "studioapp/DocumentManager/ActiveDocument/TrackList/CurrentChord/EventInfo/ChordSelector"
    ];
    for (var i = 0; i < urls.length; i++) {
        try {
            var obj = Host.Objects.getObjectByUrl(urls[i]);
            if (!obj) continue;
            var param = null;
            if (obj.findParameter) {
                param = obj.findParameter("chord");
            }
            if (!param && obj.paramList && obj.paramList.find) {
                param = obj.paramList.find("chord");
            }
            if (param) {
                return param;
            }
        } catch (e) {
        }
    }

    try {
        var addin = Host.Objects.getObjectByUrl("studioapp/DocumentManager/ActiveDocument/EditEnvironment/AddIns/Chord Selector");
        if (addin && addin.find) {
            var insp = addin.find("inspector");
            if (insp && insp.find) {
                var cs = insp.find("ChordSelector");
                if (!cs) {
                    var ce = insp.find("ChordEvent");
                    if (ce && ce.find) cs = ce.find("ChordSelector");
                }
                if (cs) {
                    var p = cs.findParameter ? cs.findParameter("chord") : (cs.paramList && cs.paramList.find ? cs.paramList.find("chord") : null);
                    if (p) return p;
                }
            }
        }
    } catch (e) {
    }
    return null;
}

function readCurrentHostChord() {
    var param = findHostChordParam();
    if (!param) return null;
    try {
        var raw = "";
        if (typeof param.string === "string" && param.string.length > 0) {
            raw = param.string;
        } else if (param.value !== undefined && param.value !== null) {
            raw = String(param.value);
        }
        return parseChordFull(raw);
    } catch (e) {
    }
    return null;
}

function applyChordToHostTrack(chordText) {
    if (!chordText) return false;
    var param = findHostChordParam();
    if (!param) return false;
    try {
        if (typeof param.fromString === "function") {
            param.fromString(chordText, true);
            return true;
        }
    } catch (e) {
    }
    try {
        if (typeof param.setValue === "function") {
            param.setValue(chordText, true);
            return true;
        }
    } catch (e) {
    }
    return false;
}

// ============================================================================
// Cubase 16 + 色彩和声量化引擎（华萃康《色彩和声》纯五跨度 + colorharmony.cn 极坐标模型）
// ============================================================================

function formatShortChord(pc, suf, flat) {
    return noteName(pc, flat) + (suf || "");
}

function signedFifthDelta(fromPc, toPc) {
    var d = mod12(kPcToCofIndex[mod12(toPc)] - kPcToCofIndex[mod12(fromPc)]);
    return d > 6 ? (d - 12) : d;
}

// 华萃康《色彩和声》：计算和弦在纯五音列上的最小覆盖跨度及上/下极点音
function computeFifthSpan(mask) {
    var pts = [];
    var seen = {};
    for (var pc = 0; pc < 12; pc++) {
        if (mask & (1 << pc)) {
            var pos = kPcToCofIndex[pc];
            if (!seen[pos]) {
                seen[pos] = true;
                pts.push(pos);
            }
        }
    }
    if (pts.length === 0) {
        return { span: 0, lowPc: 0, highPc: 0, count: 0 };
    }
    pts.sort(function (a, b) { return a - b; });
    if (pts.length === 1) {
        var p0 = kCofOrder[pts[0]];
        return { span: 0, lowPc: p0, highPc: p0, count: 1 };
    }
    var maxGap = -1;
    var maxGapIdx = 0;
    for (var i = 0; i < pts.length; i++) {
        var nextPos = (i + 1 < pts.length) ? pts[i + 1] : (pts[0] + 12);
        var gap = nextPos - pts[i];
        if (gap > maxGap) {
            maxGap = gap;
            maxGapIdx = i;
        }
    }
    var span = 12 - maxGap;
    var lowIdx = pts[(maxGapIdx + 1) % pts.length];
    var highIdx = pts[maxGapIdx];
    return {
        span: span,
        lowPc: kCofOrder[lowIdx],
        highPc: kCofOrder[highIdx],
        count: pts.length
    };
}

// 表现色彩量化模型：计算静态谐和度 r、空间张力 T、五度极角 θ、色彩温度 W 及纯五跨度 S5
function analyzeChordColor(chordObj, refRoot, refMinor) {
    var parsed = (typeof chordObj === "string") ? parseChordFull(chordObj) : chordObj;
    if (!parsed) {
        parsed = parseChordFull("C");
    }
    var root = mod12(parsed.root);
    var refR = mod12(typeof refRoot === "number" ? refRoot : root);
    var mask = parsed.mask & 0x0FFF;

    var pcs = [];
    for (var p = 0; p < 12; p++) {
        if (mask & (1 << p)) pcs.push(p);
    }

    var fs = computeFifthSpan(mask);

    // 1. 静态张力 T (0..100) 与 谐和度 r = 100 - T
    var hasTritone = false;
    var icScore = 0;
    for (var i = 0; i < pcs.length; i++) {
        for (var j = i + 1; j < pcs.length; j++) {
            var d = Math.abs(pcs[i] - pcs[j]);
            if (d > 6) d = 12 - d;
            if (d === 6) {
                hasTritone = true;
                icScore += 24;
            } else if (d === 1) {
                icScore += 11;
            } else if (d === 2) {
                icScore += 7;
            } else if (d === 3) {
                icScore += 3;
            } else if (d === 4) {
                icScore += 2;
            }
        }
    }
    if (hasTritone) {
        // 三全音与小二度并存（如 7b9 / 减七）显著拉升内部挤压张力
        for (var a = 0; a < pcs.length; a++) {
            for (var b = a + 1; b < pcs.length; b++) {
                var d2 = Math.abs(pcs[a] - pcs[b]);
                if (d2 > 6) d2 = 12 - d2;
                if (d2 === 1) icScore += 8;
            }
        }
    }
    var augBonus = (parsed.quality === "aug") ? 26 : 0;
    var sizeAdj = (pcs.length - 3) * 2;
    var tension = Math.round(icScore + fs.span * 3.8 + augBonus + sizeAdj);
    if (tension < 6) tension = 6;
    if (tension > 98) tension = 98;
    var consonance = 100 - tension;

    // 2. 五度极角 θ 与相对参考主调的五度冷暖偏置 fifthBias (-6..+6)
    var sumCos = 0;
    var sumSin = 0;
    var sumFifth = 0;
    var refCof = kPcToCofIndex[refR];
    for (var k = 0; k < pcs.length; k++) {
        var relStep = signedFifthDelta(refR, pcs[k]);
        sumFifth += relStep;
        var ang = (mod12(kPcToCofIndex[pcs[k]] - refCof) / 12.0) * Math.PI * 2.0;
        sumCos += Math.cos(ang);
        sumSin += Math.sin(ang);
    }
    var avgFifth = pcs.length > 0 ? (sumFifth / pcs.length) : 0;
    var rootFifth = signedFifthDelta(refR, root);
    var fifthBias = avgFifth * 0.65 + rootFifth * 0.35;
    var polarAngleDeg = Math.round((Math.atan2(sumSin, sumCos) * 180.0 / Math.PI + 360.0) % 360.0);

    // 3. 色彩温度 W (-100 冷/幽邃 ~ +100 暖/明朗)
    var lower = parsed.clean.toLowerCase();
    var structTemp = 22;
    if (parsed.quality === "5th" || parsed.quality === "sus2" || parsed.quality === "sus4") {
        structTemp = 4;
    } else if (parsed.quality === "dim") {
        structTemp = -44;
    } else if (parsed.quality === "aug") {
        structTemp = 12;
    } else if (parsed.quality === "min") {
        structTemp = (lower.indexOf("b5") >= 0) ? -42 : -28;
    } else if (parsed.isDom7) {
        structTemp = (lower.indexOf("b9") >= 0 || lower.indexOf("#9") >= 0) ? 6 : 18;
    } else {
        structTemp = 24;
        if (lower.indexOf("maj7") >= 0 || lower.indexOf("maj9") >= 0) structTemp += 6;
        if (lower.indexOf("#11") >= 0) structTemp += 14;
    }
    var minorCenterAdj = refMinor ? 10 : 0;
    var temperature = Math.round(structTemp + fifthBias * 14 + minorCenterAdj);
    if (temperature < -100) temperature = -100;
    if (temperature > 100) temperature = 100;

    // 4. 映射 6 档色彩色标（0深翠绿 1亮草绿 2暖金黄 3琥珀橙 4珊瑚红 5清冷青蓝）
    var colorTier = 2;
    if (tension >= 70) {
        colorTier = 4;
    } else if (temperature <= -22) {
        colorTier = 5;
    } else if (temperature >= 54) {
        colorTier = 3;
    } else if (tension <= 24) {
        colorTier = 0;
    } else if (tension <= 44) {
        colorTier = 1;
    } else {
        colorTier = 2;
    }

    return {
        parsed: parsed,
        fifthSpan: fs.span,
        lowPolePc: fs.lowPc,
        highPolePc: fs.highPc,
        tension: tension,
        consonance: consonance,
        temperature: temperature,
        fifthBias: fifthBias,
        polarAngleDeg: polarAngleDeg,
        colorTier: colorTier
    };
}

function colorMoodLabel(info, zh) {
    var t = info.temperature;
    var ten = info.tension;
    if (ten >= 75) return zh ? "高张" : "Tense";
    if (t >= 48) return zh ? "炽暖" : "Radiant";
    if (t >= 18) return zh ? "温润" : "Warm";
    if (t >= -14) return zh ? "中性" : "Neutral";
    if (t >= -44) return zh ? "清冷" : "Cool";
    return zh ? "深邃" : "Deep";
}

function analyzeChordTransition(fromChord, toChord, refRoot, refMinor) {
    var a = analyzeChordColor(fromChord, refRoot, refMinor);
    var b = analyzeChordColor(toChord, refRoot, refMinor);
    var commonMask = (a.parsed.mask & b.parsed.mask) & 0x0FFF;
    var commonCount = popcount12(commonMask);
    var vl = voiceLeadingDistance(a.parsed.mask, b.parsed.mask);
    var fifthJump = Math.abs(signedFifthDelta(a.parsed.root, b.parsed.root));
    var spatialDist = Math.round(fifthJump * 8 + vl * 5 - commonCount * 6);
    if (spatialDist < 0) spatialDist = 0;
    return {
        from: a,
        to: b,
        deltaTension: b.tension - a.tension,
        deltaTemp: b.temperature - a.temperature,
        commonCount: commonCount,
        commonMask: commonMask,
        voiceLeading: vl,
        fifthJump: fifthJump,
        spatialDist: spatialDist
    };
}

// 根据色彩/亲密度将单个列表或邻近候选映射到 6 档色标（0深绿 1亮绿 2暖金 3琥珀橙 4珊瑚红 5青蓝）
function classifyHarmonicTier(chordText, refRoot, refMinor, listIndex, totalCount) {
    var parsed = parseChordFull(chordText);
    if (!parsed) return 2;
    var col = analyzeChordColor(parsed, refRoot, refMinor);
    var scaleMask = refMinor ? 0x05AD : 0x0AB5; // 自然小调 / 自然大调
    var rotMask = 0;
    for (var i = 0; i < 12; i++) {
        if (scaleMask & (1 << i)) rotMask |= (1 << mod12(refRoot + i));
    }
    var outNotes = popcount12(parsed.mask & (~rotMask & 0x0FFF));
    if (outNotes === 0) {
        if (listIndex < 4 || col.tension <= 24) return 0;
        if (col.tension <= 46) return 1;
        return 2;
    }
    // 含调外色彩音：冷色下属借用标青蓝(5)，极高张力标珊瑚红(4)，暖色副属标琥珀橙(3)
    if (col.tension >= 72 || outNotes >= 2) {
        return (col.temperature <= -28 && col.tension < 78) ? 5 : 4;
    }
    if (col.temperature <= -18) return 5;
    if (listIndex >= Math.floor(totalCount * 0.72)) return 4;
    return 3;
}

// 双和弦 / 单和弦上下文调式推算（精确覆盖 12×16 音阶，如 C7 + D7 -> G Melodic Minor）
function inferBestScales(currChord, prevChord, zh) {
    var curr = (typeof currChord === "string") ? parseChordFull(currChord) : currChord;
    var prev = (typeof prevChord === "string") ? parseChordFull(prevChord) : prevChord;
    if (!curr) curr = parseChordFull("C");

    var useContext = !!(prev && prev.mask !== curr.mask);
    var unionMask = useContext ? ((curr.mask | prev.mask) & 0x0FFF) : (curr.mask & 0x0FFF);
    var totalNotes = popcount12(unionMask);
    if (totalNotes === 0) totalNotes = 1;

    var candidates = [];
    for (var r = 0; r < 12; r++) {
        for (var s = 0; s < kScalePresets.length; s++) {
            var preset = kScalePresets[s];
            var rot = 0;
            for (var bit = 0; bit < 12; bit++) {
                if (preset.mask & (1 << bit)) {
                    rot |= (1 << mod12(r + bit));
                }
            }
            var matched = popcount12(unionMask & rot);
            var missing = totalNotes - matched;
            var scaleSize = popcount12(preset.mask);
            var coverage = Math.round((matched * 100.0) / totalNotes);

            // 评分：100% 覆盖绝对优先；7 音标准调式优先于 8 音减音阶；主音契合度加分
            var score = matched * 100 - missing * 180;
            if (scaleSize === 7) score += 26;
            else if (scaleSize === 5 || scaleSize === 6) score += 8;
            else if (scaleSize >= 8) score -= 18;

            // 常见调式优先级（大/自然小/旋律小/和声小/Dorian/Mixolydian/Lydian/Phrygian）
            if (s === 0) score += 22;
            else if (s === 1) score += 18;
            else if (s === 3 || s === 2) score += 12;
            else if (s >= 4 && s <= 7) score += 9;
            else if (s === 8) score += 2;
            else score -= 6;

            // 根音关系加分：主音即当前/上一和弦根音，或构成 V->I / IV-V->I / ii-V->I 调性锚定
            if (r === curr.root) score += (curr.isDom7 ? 12 : 22);
            if (useContext && r === prev.root) score += 14;
            if (r === mod12(curr.root + 5)) score += (curr.isDom7 ? 30 : 12); // 当前和弦作为 V(7)
            if (useContext && r === mod12(prev.root + 7) && r === mod12(curr.root + 5)) {
                score += 20; // 经典 IV -> V 指向目标主调 I
            }
            if (useContext && r === mod12(prev.root + 10) && r === mod12(curr.root + 5)) {
                score += 20; // 经典 ii -> V 指向目标主调 I
            }
            if (useContext && r === mod12(prev.root + 5)) score += 10;
            if (r === mod12(curr.root + 7)) score += 10; // 当前和弦作为 IV

            // 大小三度一致性微调（避免大三和弦主推小调为同主音）
            if (r === curr.root) {
                var scaleHasMaj3 = !!(preset.mask & (1 << 4));
                var scaleHasMin3 = !!(preset.mask & (1 << 3));
                if (!curr.isMinor && scaleHasMaj3) score += 10;
                if (curr.isMinor && scaleHasMin3) score += 10;
            }

            var flat = preferFlatsForKey(r, (s === 1 || s === 2 || s === 3 || s === 4 || s === 5 || s === 8));
            var rName = noteName(r, flat);
            var shortScale = zh
                ? preset.zh.replace(/\s*\([^)]*\)/g, "")
                : preset.en;
            candidates.push({
                root: r,
                scaleIndex: s,
                coverage: coverage,
                missing: missing,
                score: score,
                label: rName + " " + shortScale
            });
        }
    }

    candidates.sort(function (a, b) { return b.score - a.score; });

    var out = [];
    var seen = {};
    for (var ci = 0; ci < candidates.length && out.length < 3; ci++) {
        var c = candidates[ci];
        var key = c.root + ":" + c.scaleIndex;
        if (seen[key]) continue;
        seen[key] = true;
        out.push(c);
    }
    return out;
}

// 单一终止类型反推（kind: 1=全终止 2=变格 3=半终止 4=布鲁斯/阻碍）
function buildSingleCadenceList(refRoot, refMinor, kind, complexity, zh) {
    var results = [];
    var seen = {};
    var add = function (targetChord, formula, role, prio) {
        if (!targetChord || seen[targetChord]) return;
        seen[targetChord] = true;
        results.push({ chord: targetChord, formula: formula, role: role, prio: prio || results.length });
    };

    var ext = (complexity === 1);

    if (!refMinor) {
        var fSelf = preferFlatsForKey(refRoot, false);
        var cSelf = function (off, s) { return formatShortChord(refRoot + off, s, fSelf); };
        var fFlat = function (off, s) { return formatShortChord(refRoot + off, s, true); };
        var R0 = formatShortChord(refRoot, "", fSelf);

        var I = cSelf(0, ext ? "maj7" : "");
        var ii = cSelf(2, ext ? "m7" : "m");
        var iii = cSelf(4, ext ? "m7" : "m");
        var IV = cSelf(5, ext ? "maj7" : "");
        var V = cSelf(7, ext ? "7" : "");
        var Vsus = cSelf(7, "sus4");
        var vi = cSelf(9, ext ? "m7" : "m");
        var iv = cSelf(5, ext ? "m6" : "m");
        var bVII = fFlat(10, ext ? "9" : "");
        var bVI = fFlat(8, ext ? "maj7" : "");
        var bIII = fFlat(3, ext ? "maj7" : "");

        var keyAsIV = mod12(refRoot + 7);
        var fAsIV = preferFlatsForKey(keyAsIV, false);
        var kIV_I = formatShortChord(keyAsIV, "", fAsIV);
        var kIV_V = formatShortChord(keyAsIV + 7, ext ? "7" : "", fAsIV);
        var kIV_Vsus = formatShortChord(keyAsIV + 7, "sus4", fAsIV);
        var kIV_ii = formatShortChord(keyAsIV + 2, "m", fAsIV);
        var kIV_vi = formatShortChord(keyAsIV + 9, "m", fAsIV);

        var keyAsV = mod12(refRoot + 5);
        var fAsVM = preferFlatsForKey(keyAsV, false);
        var fAsVm = preferFlatsForKey(keyAsV, true);
        var kV_IM = formatShortChord(keyAsV, ext ? "maj7" : "", fAsVM);
        var kV_IVM = formatShortChord(keyAsV + 5, "", fAsVM);
        var kV_im = formatShortChord(keyAsV, ext ? "m7" : "m", fAsVm);
        var kV_ivm = formatShortChord(keyAsV + 5, "m", fAsVm);
        var kV_bVI = formatShortChord(keyAsV + 8, "", true);
        var kV_vi = formatShortChord(keyAsV + 9, "m", fAsVM);

        var keyAsBVI = mod12(refRoot + 4);
        var fBVI = preferFlatsForKey(keyAsBVI, true);
        var kBVI_i = formatShortChord(keyAsBVI, "m", fBVI);
        var kBVI_V = formatShortChord(keyAsBVI + 7, ext ? "7" : "", fBVI);

        var keyAsBII = mod12(refRoot + 11);
        var fBII = preferFlatsForKey(keyAsBII, true);
        var kBII_i = formatShortChord(keyAsBII, "m", fBII);
        var kBII_V = formatShortChord(keyAsBII + 7, "", fBII);

        var keyRelm = mod12(refRoot + 9);
        var fRelm = preferFlatsForKey(keyRelm, true);
        var kRel_i = formatShortChord(keyRelm, "m", fRelm);
        var kRel_V = formatShortChord(keyRelm + 7, ext ? "7" : "", fRelm);

        if (kind === 1) {
            add(IV, R0 + " - " + IV + " - " + V + " - " + R0, zh ? "IV · 全终止" : "IV · Full");
            add(V, R0 + " - " + IV + " - " + V + " - " + I, zh ? "V · 属终止" : "V · Dom");
            add(ii, R0 + " - " + ii + " - " + V + " - " + R0, zh ? "ii · ii-V-I" : "ii · ii-V-I");
            add(vi, R0 + " - " + vi + " - " + ii + " - " + V, zh ? "vi · 主代理" : "vi · Sub I");
            add(kV_IM, kV_IM + " - " + kV_IVM + " - " + R0 + " - " + kV_IM, zh ? "I · 属解决" : "I · V->I");
            add(Vsus, R0 + " - " + Vsus + " - " + V + " - " + R0, zh ? "Vsus4 · 延留" : "Vsus4 · Susp");
            add(iii, R0 + " - " + iii + " - " + vi + " - " + IV, zh ? "iii · 下行桥" : "iii · Bridge");
            add(kIV_V, kIV_I + " - " + R0 + " - " + kIV_V + " - " + kIV_I, zh ? "V · 跨调全止" : "V · Mod Full");
            add(kV_im, kV_im + " - " + kV_ivm + " - " + R0 + " - " + kV_im, zh ? "i · 属向小调" : "i · V->i");
            add(iv, R0 + " - " + IV + " - " + iv + " - " + R0, zh ? "iv · 抒情回主" : "iv · Minor IV");
            add(kIV_Vsus, kIV_I + " - " + R0 + " - " + kIV_Vsus + " - " + kIV_I, zh ? "Vsus4 · 跨调" : "Vsus4 · Mod");
            add(kRel_V, kRel_i + " - " + R0 + " - " + kRel_V + " - " + kRel_i, zh ? "V/vi · 推关系小" : "V/vi");
            add(cSelf(5, "") + "/" + noteName(refRoot + 9, fSelf), R0 + " - " + cSelf(5, "") + "/" + noteName(refRoot + 9, fSelf) + " - " + V, zh ? "IV6 · 平滑低音" : "IV6 · Bass");
            add(cSelf(7, "") + "/" + noteName(refRoot + 11, fSelf), R0 + " - " + IV + " - " + cSelf(7, "") + "/" + noteName(refRoot + 11, fSelf) + " - " + R0, zh ? "V6 · 导音上行" : "V6 · Lead");
            add(kIV_ii, kIV_I + " - " + kIV_ii + " - " + kIV_V + " - " + kIV_I, zh ? "ii · 跨调" : "ii · Mod");
            add(kV_bVI, kV_im + " - " + kV_ivm + " - " + R0 + " - " + kV_bVI, zh ? "bVI · 小调阻碍" : "bVI · Decep");
            add(kBVI_V, kBVI_i + " - " + R0 + " - " + kBVI_V + " - " + kBVI_i, zh ? "V · 关系离调" : "V · Sec");
            add(cSelf(9, ""), R0 + " - " + cSelf(9, "") + " - " + kBVI_V + " - " + kBVI_i, zh ? "VI · 亮色副属" : "VI · Sec");
            add(bVII, R0 + " - " + bVII + " - " + IV + " - " + R0, zh ? "bVII · 调式全止" : "bVII · Modal");
            add(bVI, R0 + " - " + bVI + " - " + bVII + " - " + R0, zh ? "bVI · 史诗回归" : "bVI · Epic");
            add(fFlat(1, "7"), R0 + " - " + ii + " - " + fFlat(1, "7") + " - " + I, zh ? "bII7 · 三全音代" : "bII7 · SubV");
            add(kBII_V, kBII_i + " - " + R0 + " - " + kBII_V + " - " + kBII_i, zh ? "V · 拿波里解" : "V · Neap");
            add(kBII_i, kBII_i + " - " + R0 + " - " + kBII_V + " - " + kBII_i, zh ? "vii · 远调" : "vii · Dist");
            add(cSelf(11, "m7b5"), R0 + " - " + cSelf(11, "m7b5") + " - " + kRel_V + " - " + vi, zh ? "viiø7 · 小ii-V" : "viiø7");
            add(cSelf(5, "6"), R0 + " - " + cSelf(5, "6") + " - " + V + " - " + I, zh ? "IV6 · 温暖下属" : "IV6 · Warm");
            add(cSelf(2, "9"), R0 + " - " + cSelf(2, "9") + " - " + V + " - " + I, zh ? "II9 · 亮重属" : "II9 · Bright");
            add(cSelf(4, "7"), R0 + " - " + cSelf(4, "7") + " - " + vi + " - " + V, zh ? "III7 · 推关系小" : "III7 -> vi");
        } else if (kind === 2) {
            add(IV, R0 + " - " + IV + " - " + R0, zh ? "IV · 标准变格" : "IV · Plagal");
            add(iv, R0 + " - " + iv + " - " + R0, zh ? "iv · 小调变格" : "iv · Min Plagal");
            add(cSelf(5, "maj7"), R0 + " - " + cSelf(5, "maj7") + " - " + R0, zh ? "IVmaj7 · 温暖" : "IVmaj7");
            add(cSelf(5, "6"), R0 + " - " + cSelf(5, "6") + " - " + R0, zh ? "IV6 · 抒情" : "IV6 · Warm");
            add(ii, R0 + " - " + ii + " - " + IV + " - " + R0, zh ? "ii · 下属延伸" : "ii · Subdom");
            add(vi, R0 + " - " + vi + " - " + IV + " - " + R0, zh ? "vi · 过渡变格" : "vi · Link");
            add(cSelf(5, "add9"), R0 + " - " + cSelf(5, "add9") + " - " + R0, zh ? "IVadd9 · 现代" : "IVadd9");
            add(kIV_I, kIV_I + " - " + R0 + " - " + kIV_I, zh ? "I · 跨调变格" : "I · Mod Plagal");
            add(bVII, R0 + " - " + bVII + " - " + IV + " - " + R0, zh ? "bVII · 双重变格" : "bVII · Double");
            add(cSelf(5, "m7"), R0 + " - " + cSelf(5, "m7") + " - " + R0, zh ? "iv7 · 爵士变格" : "iv7 · Jazz");
            add(bVI, R0 + " - " + bVI + " - " + bVII + " - " + R0, zh ? "bVI · 史诗回主" : "bVI · Epic");
            add(cSelf(2, "m7b5"), R0 + " - " + cSelf(2, "m7b5") + " - " + R0, zh ? "iiø7 · 半减变格" : "iiø7");
            add(cSelf(0, "") + "/" + noteName(refRoot + 4, fSelf), R0 + " - " + cSelf(0, "") + "/" + noteName(refRoot + 4, fSelf) + " - " + IV, zh ? "I/3 · 顺阶低音" : "I/3 -> IV");
            add(cSelf(7, "sus4"), R0 + " - " + IV + " - " + cSelf(7, "sus4") + " - " + R0, zh ? "Vsus4 · 柔收" : "Vsus4");
            add(cSelf(0, "add9"), R0 + " - " + IV + " - " + cSelf(0, "add9"), zh ? "Iadd9 · 明亮收" : "Iadd9");
            add(cSelf(5, "m9"), R0 + " - " + cSelf(5, "m9") + " - " + I, zh ? "iv9 · Neo-Soul" : "iv9");
            add(bIII, R0 + " - " + bIII + " - " + bVII + " - " + IV, zh ? "bIII · 摇滚下属" : "bIII · Rock");
            add(fFlat(10, "maj7"), R0 + " - " + fFlat(10, "maj7") + " - " + R0, zh ? "bVIImaj7" : "bVIImaj7");
            add(kV_ivm, kV_im + " - " + kV_ivm + " - " + R0, zh ? "iv · 离调变格" : "iv · Mod");
            add(kIV_vi, kIV_I + " - " + kIV_vi + " - " + R0 + " - " + kIV_I, zh ? "vi · 跨调变格" : "vi · Mod");
            add(fFlat(8, "maj7"), R0 + " - " + fFlat(8, "maj7") + " - " + R0, zh ? "bVImaj7 · 柔暗" : "bVImaj7");
            add(fFlat(1, "maj7"), R0 + " - " + fFlat(1, "maj7") + " - " + R0, zh ? "bIImaj7 · 梦境" : "bIImaj7");
            add(cSelf(5, "sus2"), R0 + " - " + cSelf(5, "sus2") + " - " + R0, zh ? "IVsus2 · 空灵" : "IVsus2");
            add(cSelf(2, "m9"), R0 + " - " + cSelf(2, "m9") + " - " + R0, zh ? "ii9 · 柔收" : "ii9");
            add(cSelf(9, "m7"), R0 + " - " + cSelf(9, "m7") + " - " + IV + " - " + R0, zh ? "vi7 · 柔和过渡" : "vi7 · Soft");
            add(cSelf(0, "6"), R0 + " - " + IV + " - " + cSelf(0, "6"), zh ? "I6 · 温润收束" : "I6 · Warm");
            add(cSelf(4, "m7"), R0 + " - " + cSelf(4, "m7") + " - " + IV + " - " + R0, zh ? "iii7 · 柔滑桥" : "iii7 · Bridge");
        } else if (kind === 3) {
            add(V, R0 + " - " + V + " - " + R0, zh ? "V · 标准半止" : "V · Half");
            add(Vsus, R0 + " - " + Vsus + " - " + V, zh ? "Vsus4 · 悬停" : "Vsus4 · Hold");
            add(cSelf(7, "7"), R0 + " - " + cSelf(7, "7") + " - " + R0, zh ? "V7 · 强悬停" : "V7 · Dom7");
            add(ii, R0 + " - " + ii + " - " + V, zh ? "ii · 前属铺垫" : "ii -> V");
            add(IV, R0 + " - " + IV + " - " + V, zh ? "IV · 下属铺垫" : "IV -> V");
            add(cSelf(7, "7sus4"), R0 + " - " + cSelf(7, "7sus4") + " - " + V, zh ? "V7sus4 · 柔和" : "V7sus4");
            add(cSelf(7, "9"), R0 + " - " + ii + " - " + cSelf(7, "9"), zh ? "V9 · 色彩属" : "V9 · Color");
            add(cSelf(7, "13"), R0 + " - " + ii + " - " + cSelf(7, "13"), zh ? "V13 · 爵士属" : "V13 · Jazz");
            add(cSelf(2, "7"), R0 + " - " + cSelf(2, "7") + " - " + V, zh ? "V/V · 重属推V" : "V/V -> V");
            add(cSelf(5, "") + "/" + noteName(refRoot + 7, fSelf), R0 + " - " + cSelf(5, "") + "/" + noteName(refRoot + 7, fSelf) + " - " + V, zh ? "IV/5 · 属持续" : "IV/5 Pedal");
            add(iii, R0 + " - " + iii + " - " + vi + " - " + V, zh ? "iii · 起承" : "iii · Setup");
            add(vi, R0 + " - " + vi + " - " + ii + " - " + V, zh ? "vi · 走向属" : "vi -> V");
            add(kIV_V, kIV_I + " - " + R0 + " - " + kIV_V, zh ? "V · 跨调半止" : "V · Mod Half");
            add(kRel_V, kRel_i + " - " + R0 + " - " + kRel_V, zh ? "V/vi · 推关系小" : "V/vi");
            add(cSelf(4, "7"), R0 + " - " + cSelf(4, "7") + " - " + vi, zh ? "III7 · 推vi" : "III7 -> vi");
            add(cSelf(9, "7"), R0 + " - " + cSelf(9, "7") + " - " + ii, zh ? "VI7 · 推ii" : "VI7 -> ii");
            add(bVII, R0 + " - " + bVII + " - " + V, zh ? "bVII · 摇滚半止" : "bVII -> V");
            add(kBVI_V, kBVI_i + " - " + R0 + " - " + kBVI_V, zh ? "V · 离调半止" : "V · Sec Half");
            add(cSelf(6, "dim7"), R0 + " - " + cSelf(6, "dim7") + " - " + V, zh ? "#iv°7 · 半音推" : "#iv°7 -> V");
            add(fFlat(1, "7"), R0 + " - " + fFlat(1, "7") + " - " + R0, zh ? "bII7 · 三全音代" : "bII7 · SubV");
            add(cSelf(7, "aug"), R0 + " - " + cSelf(7, "aug") + " - " + I, zh ? "V+ · 增属推进" : "V+ · Aug");
            add(cSelf(7, "7b9"), R0 + " - " + ii + " - " + cSelf(7, "7b9"), zh ? "V7b9 · 强张力" : "V7b9");
            add(fFlat(8, "7"), R0 + " - " + fFlat(8, "7") + " - " + V, zh ? "bVI7 · 德式增六" : "bVI7 -> V");
            add(cSelf(2, "9"), R0 + " - " + cSelf(2, "9") + " - " + V, zh ? "II9 · 亮重属" : "II9 -> V");
            add(cSelf(7, "6"), R0 + " - " + ii + " - " + cSelf(7, "6"), zh ? "V6 · 轻快半止" : "V6 · Light");
            add(cSelf(5, "m6"), R0 + " - " + cSelf(5, "m6") + " - " + V, zh ? "iv6 · 暗色推属" : "iv6 -> V");
            add(cSelf(11, "dim7"), R0 + " - " + cSelf(11, "dim7") + " - " + I, zh ? "vii°7 · 导七" : "vii°7");
        } else {
            add(cSelf(7, "7"), R0 + " - " + cSelf(7, "7") + " - " + cSelf(5, "7") + " - " + R0, zh ? "V7 · Blues 进行" : "V7 · Blues");
            add(cSelf(5, "7"), R0 + " - " + cSelf(5, "7") + " - " + R0, zh ? "IV7 · Blues 下属" : "IV7 · Blues");
            add(vi, R0 + " - " + V + " - " + vi, zh ? "vi · 阻碍解决" : "vi · Decep");
            add(kV_vi, kV_IM + " - " + R0 + " - " + kV_vi, zh ? "vi · 跨调阻碍" : "vi · Mod Decep");
            add(cSelf(0, "7"), R0 + "7 - " + cSelf(5, "7") + " - " + cSelf(7, "7") + " - " + R0 + "7", zh ? "I7 · 蓝调主七" : "I7 · Blues");
            add(bVII, R0 + " - " + bVII + " - " + IV + " - " + R0, zh ? "bVII · 摇滚蓝调" : "bVII · Rock");
            add(cSelf(5, "9"), R0 + "7 - " + cSelf(5, "9") + " - " + R0 + "7", zh ? "IV9 · 蓝调下属" : "IV9 · Blues");
            add(cSelf(7, "9"), R0 + "7 - " + cSelf(5, "9") + " - " + cSelf(7, "9"), zh ? "V9 · 蓝调属九" : "V9 · Blues");
            add(iv, R0 + " - " + IV + " - " + iv + " - " + R0, zh ? "iv · 暗色转折" : "iv · Dark");
            add(bVI, R0 + " - " + V + " - " + bVI, zh ? "bVI · 戏剧阻碍" : "bVI · Drama");
            add(bIII, R0 + " - " + bIII + " - " + IV + " - " + R0, zh ? "bIII · 蓝调三度" : "bIII · Blues");
            add(cSelf(2, "9"), R0 + " - " + cSelf(2, "9") + " - " + cSelf(7, "9"), zh ? "II9 · 放克蓝调" : "II9 · Funk");
            add(cSelf(4, "m7"), R0 + " - " + cSelf(4, "m7") + " - " + fFlat(3, "dim7") + " - " + ii, zh ? "iii7 · 下行过渡" : "iii7 · Desc");
            add(cSelf(9, "7"), R0 + " - " + cSelf(9, "7") + " - " + cSelf(2, "7") + " - " + cSelf(7, "7"), zh ? "VI7 · 爵士回环" : "VI7 · Turn");
            add(fFlat(10, "7"), R0 + " - " + fFlat(10, "7") + " - " + R0, zh ? "bVII7 · 后门回主" : "bVII7");
            add(kV_bVI, kV_im + " - " + R0 + " - " + kV_bVI, zh ? "bVI · 跨调阻碍" : "bVI · Mod");
            add(cSelf(6, "dim7"), R0 + " - " + cSelf(5, "7") + " - " + cSelf(6, "dim7") + " - " + R0, zh ? "#iv°7 · 蓝调经过" : "#iv°7 · Pass");
            add(fFlat(3, "dim7"), R0 + " - " + fFlat(3, "dim7") + " - " + ii + " - " + V, zh ? "biii°7 · 半音下行" : "biii°7 · Chrom");
            add(fFlat(1, "9"), R0 + "7 - " + fFlat(1, "9") + " - " + R0 + "7", zh ? "bII9 · 爵士收尾" : "bII9 · Turn");
            add(fFlat(8, "7"), R0 + " - " + fFlat(8, "7") + " - " + cSelf(7, "7") + " - " + R0, zh ? "bVI7 · 强推属" : "bVI7 -> V7");
            add(cSelf(7, "13"), R0 + "7 - " + cSelf(5, "9") + " - " + cSelf(7, "13"), zh ? "V13 · 爵士蓝调" : "V13 · Jazz");
            add(cSelf(0, "9"), R0 + "9 - " + cSelf(5, "9") + " - " + cSelf(7, "9"), zh ? "I9 · 放克主九" : "I9 · Funk");
            add(fFlat(3, "7"), R0 + " - " + fFlat(3, "7") + " - " + cSelf(2, "7") + " - " + fFlat(1, "7"), zh ? "bIII7 · 半音链" : "bIII7");
            add(cSelf(1, "dim7"), R0 + " - " + cSelf(1, "dim7") + " - " + ii, zh ? "#i°7 · 上行经过" : "#i°7 -> ii");
            add(cSelf(7, "7#5"), R0 + " - " + cSelf(5, "7") + " - " + cSelf(7, "7#5") + " - " + I, zh ? "V7#5 · 增属蓝调" : "V7#5");
            add(cSelf(5, "13"), R0 + "7 - " + cSelf(5, "13") + " - " + R0 + "7", zh ? "IV13 · 爵士下属" : "IV13");
            add(cSelf(0, "6"), R0 + " - " + cSelf(5, "7") + " - " + cSelf(0, "6"), zh ? "I6 · 摇摆收尾" : "I6 · Swing");
        }
    } else {
        var fm = preferFlatsForKey(refRoot, true);
        var cm = function (off, s) { return formatShortChord(refRoot + off, s, fm); };
        var fFlatM = function (off, s) { return formatShortChord(refRoot + off, s, true); };
        var Rm = formatShortChord(refRoot, "m", fm);

        var ivm = cm(5, ext ? "m7" : "m");
        var Vm7 = cm(7, "7");
        var VM = cm(7, "");
        var bIIIM = cm(3, ext ? "maj7" : "");
        var bVIM = cm(8, ext ? "maj7" : "");
        var bVIIM = cm(10, ext ? "7" : "");
        var iio = cm(2, "m7b5");

        var relMaj = mod12(refRoot + 3);
        var fRM = preferFlatsForKey(relMaj, false);
        var rm_I = formatShortChord(relMaj, "", fRM);
        var rm_IV = formatShortChord(relMaj + 5, ext ? "maj7" : "", fRM);
        var rm_V = formatShortChord(relMaj + 7, ext ? "7" : "", fRM);

        var asIIMaj = mod12(refRoot + 10);
        var fII = preferFlatsForKey(asIIMaj, false);
        var ii_I = formatShortChord(asIIMaj, ext ? "maj7" : "", fII);
        var ii_V = formatShortChord(asIIMaj + 7, "7", fII);

        var asIVMin = mod12(refRoot + 7);
        var fIVm = preferFlatsForKey(asIVMin, true);
        var ivm_i = formatShortChord(asIVMin, "m", fIVm);
        var ivm_V = formatShortChord(asIVMin + 7, "7", fIVm);

        if (kind === 1) {
            add(ivm, Rm + " - " + ivm + " - " + Vm7 + " - " + Rm, zh ? "iv · 小调全止" : "iv · Min Full");
            add(Vm7, Rm + " - " + iio + " - " + Vm7 + " - " + Rm, zh ? "V7 · 和声属七" : "V7 · Harm V7");
            add(bVIM, Rm + " - " + bVIM + " - " + bVIIM + " - " + Rm, zh ? "bVI · 史诗进行" : "bVI · Epic");
            add(bIIIM, Rm + " - " + bIIIM + " - " + bVIM + " - " + bVIIM, zh ? "bIII · 关系大" : "bIII · Rel I");
            add(bVIIM, Rm + " - " + bVIIM + " - " + bVIM + " - " + VM, zh ? "bVII · 安达卢西亚" : "bVII · Desc");
            add(iio, Rm + " - " + iio + " - " + Vm7 + " - " + Rm, zh ? "iiø7 · 小调ii-V" : "iiø7");
            add(cm(7, "m"), Rm + " - " + ivm + " - " + cm(7, "m") + " - " + Rm, zh ? "v · 自然小属" : "v · Soft v");
            add(ii_V, Rm + " - " + ii_V + " - " + ii_I, zh ? "V7 · ii-V-I" : "V7 · ii-V-I");
            add(rm_IV, rm_I + " - " + Rm + " - " + rm_IV + " - " + rm_V, zh ? "IV · 关系大调" : "IV · Rel Maj");
            add(rm_V, Rm + " - " + rm_IV + " - " + rm_V + " - " + rm_I, zh ? "V · 回关系大" : "V -> Rel I");
            add(cm(7, "sus4"), Rm + " - " + cm(7, "sus4") + " - " + VM + " - " + Rm, zh ? "Vsus4 · 延留" : "Vsus4");
            add(cm(0, "m7"), Rm + " - " + ivm + " - " + Vm7 + " - " + cm(0, "m7"), zh ? "im7 · 柔和回归" : "im7");
            add(cm(5, ""), Rm + " - " + cm(5, "") + " - " + bVIIM + " - " + Rm, zh ? "IV · 多利亚亮" : "IV · Dorian");
            add(cm(5, "m6"), Rm + " - " + cm(5, "m6") + " - " + Rm, zh ? "iv6 · 古典抒情" : "iv6");
            add(ivm_V, ivm_i + " - " + Rm + " - " + ivm_V + " - " + ivm_i, zh ? "V7 · 跨调小全" : "V7 · Mod Min");
            add(ii_I, Rm + " - " + ii_V + " - " + ii_I, zh ? "I · 跨调主" : "I · Mod I");
            add(cm(0, ""), Rm + " - " + ivm + " - " + VM + " - " + cm(0, ""), zh ? "I · 皮卡第大三" : "I · Picardy");
            add(fFlatM(1, ""), Rm + " - " + fFlatM(1, "") + " - " + VM + " - " + Rm, zh ? "bII · 拿波里" : "bII · Neap");
            add(cm(11, "dim7"), Rm + " - " + cm(11, "dim7") + " - " + Rm, zh ? "vii°7 · 导七" : "vii°7");
            add(cm(7, "7b9"), Rm + " - " + iio + " - " + cm(7, "7b9") + " - " + Rm, zh ? "V7b9 · 强张力" : "V7b9");
            add(fFlatM(1, "7"), Rm + " - " + iio + " - " + fFlatM(1, "7") + " - " + Rm, zh ? "bII7 · 三全音代" : "bII7 · SubV");
            add(cm(9, "m7b5"), Rm + " - " + cm(9, "m7b5") + " - " + ivm + " - " + VM, zh ? "viø7 · 旋律小" : "viø7");
            add(cm(7, "7#5"), Rm + " - " + iio + " - " + cm(7, "7#5") + " - " + Rm, zh ? "V7#5 · 增属" : "V7#5");
            add(cm(3, "aug"), Rm + " - " + cm(3, "aug") + " - " + bVIM, zh ? "bIII+ · 和声小" : "bIII+");
            add(cm(5, "m9"), Rm + " - " + cm(5, "m9") + " - " + Vm7 + " - " + Rm, zh ? "iv9 · 现代下属" : "iv9 · Modern");
            add(cm(8, "maj7"), Rm + " - " + cm(8, "maj7") + " - " + Vm7 + " - " + Rm, zh ? "bVImaj7 · 抒情" : "bVImaj7");
            add(cm(10, "9"), Rm + " - " + cm(10, "9") + " - " + bVIM + " - " + VM, zh ? "bVII9 · 推进" : "bVII9");
        } else if (kind === 2) {
            add(ivm, Rm + " - " + ivm + " - " + Rm, zh ? "iv · 小调变格" : "iv · Plagal");
            add(bVIM, Rm + " - " + bVIM + " - " + Rm, zh ? "bVI · 史诗变格" : "bVI · Epic");
            add(bVIIM, Rm + " - " + bVIIM + " - " + Rm, zh ? "bVII · 调式回主" : "bVII · Modal");
            add(cm(5, "m6"), Rm + " - " + cm(5, "m6") + " - " + Rm, zh ? "iv6 · 古典" : "iv6");
            add(cm(5, ""), Rm + " - " + cm(5, "") + " - " + Rm, zh ? "IV · 多利亚变格" : "IV · Dorian");
            add(bIIIM, Rm + " - " + bIIIM + " - " + ivm + " - " + Rm, zh ? "bIII · 舒展" : "bIII");
            add(iio, Rm + " - " + iio + " - " + Rm, zh ? "iiø7 · 半减" : "iiø7");
            add(cm(5, "m9"), Rm + " - " + cm(5, "m9") + " - " + Rm, zh ? "iv9 · Neo-Soul" : "iv9");
            add(cm(8, "maj7"), Rm + " - " + cm(8, "maj7") + " - " + Rm, zh ? "bVImaj7" : "bVImaj7");
            add(cm(0, "m9"), Rm + " - " + ivm + " - " + cm(0, "m9"), zh ? "im9 · 柔和收" : "im9");
            add(cm(7, "m7"), Rm + " - " + cm(7, "m7") + " - " + ivm + " - " + Rm, zh ? "v7 · 柔和下行" : "v7");
            add(cm(3, "maj7"), Rm + " - " + cm(3, "maj7") + " - " + Rm, zh ? "bIIImaj7" : "bIIImaj7");
            add(cm(0, "m") + "/" + noteName(refRoot + 3, fm), Rm + " - " + cm(0, "m") + "/" + noteName(refRoot + 3, fm) + " - " + ivm, zh ? "i/3 · 低音上行" : "i/3");
            add(cm(10, "9"), Rm + " - " + cm(10, "9") + " - " + Rm, zh ? "bVII9 · R&B" : "bVII9");
            add(rm_IV, rm_I + " - " + rm_IV + " - " + Rm, zh ? "IV · 关系下属" : "IV · Rel");
            add(ivm_i, ivm_i + " - " + Rm + " - " + ivm_i, zh ? "i · 跨调变格" : "i · Mod");
            add(cm(0, ""), Rm + " - " + ivm + " - " + cm(0, ""), zh ? "I · 大三收束" : "I · Picardy");
            add(fFlatM(1, ""), Rm + " - " + fFlatM(1, "") + " - " + Rm, zh ? "bII · 弗里吉亚" : "bII · Phryg");
            add(fFlatM(1, "maj7"), Rm + " - " + fFlatM(1, "maj7") + " - " + Rm, zh ? "bIImaj7 · 悬疑" : "bIImaj7");
            add(cm(9, "m7b5"), Rm + " - " + cm(9, "m7b5") + " - " + ivm, zh ? "viø7 · 旋律小" : "viø7");
            add(cm(5, "m11"), Rm + " - " + cm(5, "m11") + " - " + Rm, zh ? "iv11 · 氛围" : "iv11");
            add(cm(0, "m6"), Rm + " - " + ivm + " - " + cm(0, "m6"), zh ? "im6 · 电影感" : "im6");
            add(cm(5, "sus2"), Rm + " - " + cm(5, "sus2") + " - " + Rm, zh ? "IVsus2 · 清澈" : "IVsus2");
            add(cm(8, "6"), Rm + " - " + cm(8, "6") + " - " + Rm, zh ? "bVI6 · 柔美" : "bVI6");
            add(cm(3, "6"), Rm + " - " + cm(3, "6") + " - " + Rm, zh ? "bIII6 · 明朗" : "bIII6");
            add(cm(7, "sus4"), Rm + " - " + cm(7, "sus4") + " - " + Rm, zh ? "Vsus4 · 柔悬" : "Vsus4");
            add(cm(2, "m7"), Rm + " - " + cm(2, "m7") + " - " + Rm, zh ? "ii7 · 多利亚" : "ii7 · Dorian");
        } else if (kind === 3) {
            add(VM, Rm + " - " + VM + " - " + Rm, zh ? "V · 小调半止" : "V · Half");
            add(Vm7, Rm + " - " + ivm + " - " + Vm7, zh ? "V7 · 强悬停" : "V7 · Tension");
            add(cm(7, "sus4"), Rm + " - " + cm(7, "sus4") + " - " + VM, zh ? "Vsus4 · 延留" : "Vsus4");
            add(ivm, Rm + " - " + ivm + " - " + VM, zh ? "iv · 前属" : "iv -> V");
            add(bVIM, Rm + " - " + bVIM + " - " + VM, zh ? "bVI · 弗里吉亚" : "bVI -> V");
            add(iio, Rm + " - " + iio + " - " + VM, zh ? "iiø7 · 前属" : "iiø7 -> V");
            add(bVIIM, Rm + " - " + bVIIM + " - " + VM, zh ? "bVII · 铺垫" : "bVII");
            add(bIIIM, Rm + " - " + bIIIM + " - " + VM, zh ? "bIII · 过渡" : "bIII");
            add(ii_V, Rm + " - " + ii_V, zh ? "V7 · 推向大调" : "V7 · ii-V");
            add(rm_V, Rm + " - " + rm_IV + " - " + rm_V, zh ? "V · 关系大属" : "V · Rel");
            add(ivm_V, ivm_i + " - " + Rm + " - " + ivm_V, zh ? "V · 跨调半止" : "V · Mod");
            add(cm(2, "7"), Rm + " - " + cm(2, "7") + " - " + VM, zh ? "V/V · 重属" : "V/V -> V");
            add(cm(0, "7"), Rm + " - " + cm(0, "7") + " - " + ivm, zh ? "V/iv · 推下属" : "V/iv");
            add(cm(3, "7"), Rm + " - " + cm(3, "7") + " - " + bVIM, zh ? "V/bVI · 副属" : "V/bVI");
            add(fFlatM(1, ""), Rm + " - " + fFlatM(1, "") + " - " + VM, zh ? "bII · 拿波里" : "bII -> V");
            add(cm(7, "7b9"), Rm + " - " + iio + " - " + cm(7, "7b9"), zh ? "V7b9 · 戏剧" : "V7b9");
            add(cm(7, "7#5"), Rm + " - " + iio + " - " + cm(7, "7#5"), zh ? "V7#5 · 爵士属" : "V7#5");
            add(cm(6, "dim7"), Rm + " - " + cm(6, "dim7") + " - " + VM, zh ? "#iv°7 · 推属" : "#iv°7");
            add(fFlatM(1, "7"), Rm + " - " + fFlatM(1, "7") + " - " + Rm, zh ? "bII7 · 三全音代" : "bII7");
            add(cm(11, "dim7"), Rm + " - " + cm(11, "dim7") + " - " + Rm, zh ? "vii°7 · 导七" : "vii°7");
            add(cm(7, "7sus4"), Rm + " - " + ivm + " - " + cm(7, "7sus4"), zh ? "V7sus4 · 柔和" : "V7sus4");
            add(cm(8, "7"), Rm + " - " + cm(8, "7") + " - " + VM, zh ? "bVI7 · 德式增六" : "bVI7 -> V");
            add(cm(2, "9"), Rm + " - " + cm(2, "9") + " - " + VM, zh ? "II9 · 亮重属" : "II9 -> V");
            add(cm(7, "aug"), Rm + " - " + cm(7, "aug") + " - " + Rm, zh ? "V+ · 增属" : "V+");
            add(cm(5, "m6"), Rm + " - " + cm(5, "m6") + " - " + VM, zh ? "iv6 · 古典半止" : "iv6 -> V");
            add(cm(7, "9"), Rm + " - " + iio + " - " + cm(7, "9"), zh ? "V9 · 暖属" : "V9");
            add(cm(10, "9"), Rm + " - " + cm(10, "9") + " - " + VM, zh ? "bVII9 · 铺垫" : "bVII9");
        } else {
            add(bVIM, Rm + " - " + Vm7 + " - " + bVIM, zh ? "bVI · 小调阻碍" : "bVI · Decep");
            add(cm(5, "m7"), Rm + "7 - " + cm(5, "m7") + " - " + Rm + "7", zh ? "iv7 · 小调Blues" : "iv7 · Blues");
            add(cm(7, "m7"), Rm + "7 - " + cm(7, "m7") + " - " + cm(5, "m7") + " - " + Rm + "7", zh ? "v7 · 小调Blues" : "v7 · Blues");
            add(cm(0, "m7"), Rm + "7 - " + cm(5, "m7") + " - " + cm(7, "7") + " - " + Rm + "7", zh ? "im7 · 蓝调主" : "im7 · Blues");
            add(bVIIM, Rm + " - " + bVIIM + " - " + bVIM + " - " + bVIIM, zh ? "bVII · 摇滚推进" : "bVII");
            add(bIIIM, Rm + " - " + bVIIM + " - " + bIIIM, zh ? "bIII · 转明朗" : "bIII");
            add(cm(5, ""), Rm + " - " + cm(5, "") + " - " + bVIIM + " - " + Rm, zh ? "IV · 多利亚明" : "IV · Dorian");
            add(cm(8, "maj7"), Rm + " - " + Vm7 + " - " + cm(8, "maj7"), zh ? "bVImaj7 · 柔阻碍" : "bVImaj7");
            add(rm_I, Rm + " - " + rm_IV + " - " + rm_V + " - " + rm_I, zh ? "bIII · 关系大" : "Rel I");
            add(iio, Rm + " - " + iio + " - " + cm(7, "7b9") + " - " + Rm, zh ? "iiø7 · 爵士蓝调" : "iiø7");
            add(cm(5, "9"), Rm + " - " + cm(5, "9") + " - " + Rm, zh ? "IV9 · 放克小调" : "IV9 · Funk");
            add(cm(10, "9"), Rm + " - " + cm(10, "9") + " - " + Rm, zh ? "bVII9 · 律动" : "bVII9");
            add(cm(8, "7"), Rm + " - " + cm(8, "7") + " - " + cm(7, "7") + " - " + Rm, zh ? "bVI7 · 蓝调降六" : "bVI7");
            add(cm(0, ""), Rm + " - " + Vm7 + " - " + cm(0, ""), zh ? "I · 皮卡第阻碍" : "I · Picardy");
            add(fFlatM(1, "maj7"), Rm + " - " + fFlatM(1, "maj7") + " - " + Rm, zh ? "bIImaj7 · 悬疑" : "bIImaj7");
            add(cm(9, "m7b5"), Rm + " - " + cm(9, "m7b5") + " - " + bVIM, zh ? "viø7 · 旋律小" : "viø7");
            add(cm(6, "dim7"), Rm + " - " + cm(6, "dim7") + " - " + VM, zh ? "#iv°7 · 经过减" : "#iv°7");
            add(fFlatM(1, "7"), Rm + " - " + fFlatM(1, "7") + " - " + Rm, zh ? "bII7 · 三全音代" : "bII7");
            add(ii_V, Rm + " - " + ii_V + " - " + ii_I, zh ? "bVII7 · ii-V" : "ii-V");
            add(cm(7, "7b9"), Rm + " - " + cm(8, "7") + " - " + cm(7, "7b9") + " - " + Rm, zh ? "V7b9 · 强回归" : "V7b9");
            add(cm(0, "m6"), Rm + " - " + cm(5, "m7") + " - " + cm(0, "m6"), zh ? "im6 · 爵士蓝调" : "im6");
            add(cm(7, "7#5"), Rm + " - " + cm(5, "m7") + " - " + cm(7, "7#5") + " - " + Rm, zh ? "V7#5 · 增属" : "V7#5");
            add(cm(11, "dim7"), Rm + " - " + cm(11, "dim7") + " - " + Rm, zh ? "vii°7 · 戏剧" : "vii°7");
            add(cm(2, "7"), Rm + " - " + cm(2, "7") + " - " + VM, zh ? "II7 · 重属推进" : "II7");
            add(cm(5, "m9"), Rm + " - " + cm(5, "m9") + " - " + cm(7, "m7") + " - " + Rm, zh ? "iv9 · Neo-Soul" : "iv9");
            add(cm(3, "maj7"), Rm + " - " + cm(3, "maj7") + " - " + bVIM, zh ? "bIIImaj7 · 柔亮" : "bIIImaj7");
            add(cm(7, "sus4"), Rm + " - " + cm(7, "sus4") + " - " + Rm, zh ? "Vsus4 · 蓝调悬" : "Vsus4");
        }
    }
    return results;
}

// 算法 0：跨 24 调终止式反推（cadenceType: 0=全部韵律 1=全终止 2=变格 3=半终止 4=布鲁斯，输出 24 条带动态色标）
function buildCubaseCadenceSlots(refRoot, refMinor, cadenceType, complexity, zh) {
    var raw = [];
    if (cadenceType === 0) {
        // 对齐 Cubase 16「所有韵律」：融合四种终止式并按亲密度/色标平滑排序（绿→黄→橙→红/蓝）
        var seen = {};
        var lists = [
            buildSingleCadenceList(refRoot, refMinor, 1, complexity, zh),
            buildSingleCadenceList(refRoot, refMinor, 3, complexity, zh),
            buildSingleCadenceList(refRoot, refMinor, 2, complexity, zh),
            buildSingleCadenceList(refRoot, refMinor, 4, complexity, zh)
        ];
        for (var idx = 0; idx < 24; idx++) {
            for (var li = 0; li < lists.length; li++) {
                var item = lists[li][idx];
                if (!item || seen[item.chord]) continue;
                seen[item.chord] = true;
                raw.push(item);
            }
        }
        raw = raw.slice(0, kProgSlotCount);
    } else {
        raw = buildSingleCadenceList(refRoot, refMinor, cadenceType, complexity, zh).slice(0, kProgSlotCount);
    }

    var out = [];
    for (var i = 0; i < raw.length; i++) {
        out.push({
            chord: raw[i].chord,
            formula: raw[i].formula,
            role: raw[i].role,
            tier: classifyHarmonicTier(raw[i].chord, refRoot, refMinor, i, raw.length)
        });
    }
    // 全部韵律模式下按亲密度色标分组排序（深绿→亮绿→暖金→琥珀→青蓝→珊瑚红），复刻 Cubase 视觉梯度
    if (cadenceType === 0) {
        var tierOrder = [0, 1, 2, 3, 5, 4];
        out.sort(function (a, b) {
            return tierOrder.indexOf(a.tier) - tierOrder.indexOf(b.tier);
        });
    }
    return out;
}

// 算法 1：精确 12-bit 共同音与声部平滑度引擎（24 条，带动态色标）
function buildCommonNotesSlots(refChord, complexity, zh) {
    var root = refChord ? refChord.root : 0;
    var refMask = refChord ? refChord.mask : intervalsToMask(root, [0, 4, 7]);
    var refClean = refChord ? refChord.clean : noteName(root, false);
    var refMinor = refChord ? refChord.isMinor : false;
    var flat = preferFlatsForKey(root, refMinor);

    var templates = (complexity === 0)
        ? [
            { suf: "", iv: [0, 4, 7] },
            { suf: "m", iv: [0, 3, 7] },
            { suf: "maj7", iv: [0, 4, 7, 11] },
            { suf: "m7", iv: [0, 3, 7, 10] },
            { suf: "7", iv: [0, 4, 7, 10] },
            { suf: "sus4", iv: [0, 5, 7] },
            { suf: "6", iv: [0, 4, 7, 9] },
            { suf: "add9", iv: [0, 4, 7, 2] }
        ]
        : [
            { suf: "maj7", iv: [0, 4, 7, 11] },
            { suf: "m7", iv: [0, 3, 7, 10] },
            { suf: "7", iv: [0, 4, 7, 10] },
            { suf: "m7b5", iv: [0, 3, 6, 10] },
            { suf: "dim7", iv: [0, 3, 6, 9] },
            { suf: "aug", iv: [0, 4, 8] },
            { suf: "9", iv: [0, 4, 7, 10, 2] },
            { suf: "m9", iv: [0, 3, 7, 10, 2] },
            { suf: "maj9", iv: [0, 4, 7, 11, 2] },
            { suf: "6", iv: [0, 4, 7, 9] },
            { suf: "", iv: [0, 4, 7] },
            { suf: "m", iv: [0, 3, 7] }
        ];

    var scored = [];
    for (var r = 0; r < 12; r++) {
        for (var t = 0; t < templates.length; t++) {
            var tpl = templates[t];
            var name = musicalNoteName(r, flat) + tpl.suf;
            if (name.toLowerCase() === refClean.toLowerCase()) continue;
            var candMask = intervalsToMask(r, tpl.iv);
            if (candMask === refMask && r === root) continue;

            var sharedMask = refMask & candMask;
            var common = popcount12(sharedMask);
            if (common < 1) continue;
            var vl = voiceLeadingDistance(refMask, candMask);
            var rootBonus = (r !== root) ? 8 : 0;
            var score = common * 100 - vl * 7 + rootBonus - (tpl.iv.length > 4 ? 3 : 0);

            var sharedStr = maskToNoteList(sharedMask, flat);
            var formula = sharedStr;
            var role = zh
                ? (r === root ? "同根变色" : (common >= 3 ? "极平滑 · " + common + "共音" : (vl <= 2 ? "平滑 · " + common + "共音" : common + " 共同音")))
                : (r === root ? "Same root" : (common >= 3 ? "Smooth · " + common + " shared" : (vl <= 2 ? "Close · " + common + " shared" : common + " shared")));
            var tier = (common >= 3 && vl <= 2) ? 0 : (common >= 2 && vl <= 3 ? 1 : (common >= 2 ? 2 : (vl <= 4 ? 3 : 4)));
            scored.push({ chord: name, formula: formula, role: role, tier: tier, score: score, root: r });
        }
    }

    scored.sort(function (a, b) { return b.score - a.score; });

    var out = [];
    var rootCount = {};
    for (var i = 0; i < scored.length && out.length < kProgSlotCount; i++) {
        var it = scored[i];
        rootCount[it.root] = (rootCount[it.root] || 0) + 1;
        if (rootCount[it.root] > 2) continue;
        out.push({ chord: it.chord, formula: it.formula, role: it.role, tier: it.tier });
    }
    return out;
}

// 算法 2：流行 / 爵士 / R&B / 电影配乐经典进行（24 条，带动态色标）
function buildPopJazzSlots(rootPc, isMinor, complexity, zh) {
    var flat = preferFlatsForKey(rootPc, isMinor);
    var C = function (off, suf, bassOff) { return buildChord(rootPc, off, suf, flat, bassOff); };
    var F = function (off, suf, bassOff) { return buildChord(rootPc, off, suf, true, bassOff); };
    var jazz = (complexity === 1);
    var I = C(0, isMinor ? "m" : "");
    var raw = [];

    if (!isMinor) {
        if (!jazz) {
            raw = [
                { chord: C(7, ""), formula: I + " - " + C(7, "") + " - " + C(9, "m") + " - " + C(5, ""), role: zh ? "V · 1-5-6-4" : "V · 1-5-6-4" },
                { chord: C(9, "m"), formula: I + " - " + C(9, "m") + " - " + C(5, "") + " - " + C(7, ""), role: zh ? "vi · 1-6-4-5" : "vi · 1-6-4-5" },
                { chord: C(5, ""), formula: C(5, "") + " - " + C(7, "") + " - " + C(4, "m") + " - " + C(9, "m"), role: zh ? "IV · 4-5-3-6" : "IV · J-Pop" },
                { chord: C(4, "m"), formula: C(5, "") + " - " + C(7, "") + " - " + C(4, "m") + " - " + C(9, "m"), role: zh ? "iii · 4-5-3-6" : "iii · J-Pop" },
                { chord: C(2, "m"), formula: C(9, "m") + " - " + C(2, "m") + " - " + C(7, "") + " - " + I, role: zh ? "ii · 6-2-5-1" : "ii · 6-2-5-1" },
                { chord: C(7, "", 11), formula: I + " - " + C(7, "", 11) + " - " + C(9, "m") + " - " + C(4, "m", 7), role: zh ? "V/7 · 卡农下行" : "V/7 · Canon" },
                { chord: C(5, "", 9), formula: C(9, "m") + " - " + C(4, "m") + " - " + C(5, "", 9) + " - " + C(7, ""), role: zh ? "IV/3 · 顺阶低音" : "IV/3 · Walk" },
                { chord: C(0, "", 4), formula: I + " - " + C(0, "", 4) + " - " + C(5, "") + " - " + C(7, ""), role: zh ? "I/3 · 柔滑过渡" : "I/3 · Pass" },
                { chord: C(7, "sus4"), formula: C(5, "") + " - " + C(7, "sus4") + " - " + C(7, "") + " - " + I, role: zh ? "Vsus4 · 副歌前" : "Vsus4 · Lift" },
                { chord: C(5, "maj7"), formula: C(5, "maj7") + " - " + C(4, "m7") + " - " + C(2, "m7") + " - " + I, role: zh ? "IVmaj7 · 都市" : "IVmaj7" },
                { chord: C(9, "m7"), formula: I + " - " + C(9, "m7") + " - " + C(2, "m7") + " - " + C(7, "7"), role: zh ? "vi7 · 轻爵士" : "vi7 · Smooth" },
                { chord: C(0, "add9"), formula: C(0, "add9") + " - " + C(7, "") + " - " + C(9, "m7") + " - " + C(5, "add9"), role: zh ? "Iadd9 · 民谣" : "Iadd9 · Folk" },
                { chord: C(5, "m"), formula: I + " - " + C(5, "") + " - " + C(5, "m") + " - " + I, role: zh ? "iv · 抒情小四" : "iv · Ballad" },
                { chord: C(4, "7"), formula: I + " - " + C(4, "7") + " - " + C(9, "m") + " - " + C(5, ""), role: zh ? "III7 · 推向vi" : "III7 -> vi" },
                { chord: F(10, ""), formula: I + " - " + F(10, "") + " - " + C(5, "") + " - " + I, role: zh ? "bVII · 摇滚进行" : "bVII · Rock" },
                { chord: F(8, ""), formula: I + " - " + F(8, "") + " - " + F(10, "") + " - " + I, role: zh ? "bVI · 史诗流行" : "bVI · Epic" },
                { chord: C(2, "7"), formula: I + " - " + C(2, "7") + " - " + C(5, "") + " - " + C(7, ""), role: zh ? "II7 · 明亮重属" : "II7 · Bright" },
                { chord: F(3, ""), formula: I + " - " + F(3, "") + " - " + C(5, "") + " - " + I, role: zh ? "bIII · 摇滚色彩" : "bIII · Rock" },
                { chord: C(2, "m7b5"), formula: C(5, "") + " - " + C(2, "m7b5") + " - " + I, role: zh ? "iiø7 · 感伤转折" : "iiø7" },
                { chord: C(7, "7"), formula: C(2, "m7") + " - " + C(7, "7") + " - " + I, role: zh ? "V7 · 经典解决" : "V7 · Resolve" },
                { chord: C(9, "7"), formula: I + " - " + C(9, "7") + " - " + C(2, "m") + " - " + C(7, ""), role: zh ? "VI7 · 推向ii" : "VI7 -> ii" },
                { chord: C(5, "add9"), formula: I + " - " + C(5, "add9") + " - " + C(9, "m7") + " - " + C(7, "sus4"), role: zh ? "IVadd9 · 治愈" : "IVadd9" },
                { chord: F(1, "maj7"), formula: I + " - " + F(1, "maj7") + " - " + I, role: zh ? "bIImaj7 · 电影" : "bIImaj7" },
                { chord: C(6, "dim7"), formula: C(5, "") + " - " + C(6, "dim7") + " - " + C(7, ""), role: zh ? "#iv°7 · 戏剧推" : "#iv°7" }
            ];
        } else {
            raw = [
                { chord: C(2, "m9"), formula: C(2, "m9") + " - " + C(7, "13") + " - " + C(0, "maj9"), role: zh ? "ii9 · 爵士ii-V-I" : "ii9 · ii-V-I" },
                { chord: C(7, "13"), formula: C(2, "m9") + " - " + C(7, "13") + " - " + C(0, "maj9"), role: zh ? "V13 · 爵士属" : "V13 · Jazz" },
                { chord: C(0, "maj9"), formula: C(5, "maj9") + " - " + C(4, "m7") + " - " + C(2, "m9") + " - " + C(0, "maj9"), role: zh ? "Imaj9 · 现代主" : "Imaj9" },
                { chord: C(9, "m9"), formula: C(0, "maj9") + " - " + C(9, "m9") + " - " + C(2, "m9") + " - " + C(7, "13"), role: zh ? "vi9 · 1-6-2-5" : "vi9 · Turn" },
                { chord: C(4, "m7"), formula: C(4, "m7") + " - " + C(9, "7b9") + " - " + C(2, "m9") + " - " + C(7, "13"), role: zh ? "iii7 · 3-6-2-5" : "iii7 · Jazz" },
                { chord: C(5, "maj9"), formula: C(5, "maj9") + " - " + C(4, "7b9") + " - " + C(9, "m9"), role: zh ? "IVmaj9 · R&B" : "IVmaj9 · R&B" },
                { chord: C(7, "7sus4"), formula: C(2, "m11") + " - " + C(7, "7sus4") + " - " + C(0, "maj9"), role: zh ? "V7sus4 · 柔和" : "V7sus4" },
                { chord: C(5, "m9"), formula: C(5, "maj9") + " - " + C(5, "m9") + " - " + C(0, "maj9"), role: zh ? "iv9 · Neo-Soul" : "iv9 · Soul" },
                { chord: F(10, "9"), formula: C(5, "m9") + " - " + F(10, "9") + " - " + C(0, "maj9"), role: zh ? "bVII9 · 后门解决" : "bVII9 · Back" },
                { chord: C(4, "7b9"), formula: C(5, "maj7") + " - " + C(4, "7b9") + " - " + C(9, "m9"), role: zh ? "V7/vi · 副属" : "V7/vi" },
                { chord: C(9, "7b9"), formula: C(4, "m7") + " - " + C(9, "7b9") + " - " + C(2, "m9"), role: zh ? "V7/ii · 副属" : "V7/ii" },
                { chord: C(0, "9"), formula: C(0, "maj7") + " - " + C(0, "9") + " - " + C(5, "maj9"), role: zh ? "V9/IV · 推下属" : "V9/IV" },
                { chord: C(2, "9"), formula: C(0, "maj9") + " - " + C(2, "9") + " - " + C(7, "13"), role: zh ? "V9/V · 亮重属" : "V9/V" },
                { chord: F(1, "7"), formula: C(2, "m9") + " - " + F(1, "7") + " - " + C(0, "maj9"), role: zh ? "bII7 · 三全音代" : "bII7 · SubV" },
                { chord: C(6, "m7b5"), formula: C(5, "maj7") + " - " + C(6, "m7b5") + " - " + C(7, "13"), role: zh ? "#ivø7 · 半音上行" : "#ivø7" },
                { chord: F(3, "dim7"), formula: C(4, "m7") + " - " + F(3, "dim7") + " - " + C(2, "m7"), role: zh ? "biii°7 · 经过减" : "biii°7" },
                { chord: F(8, "maj7"), formula: C(0, "maj7") + " - " + F(8, "maj7") + " - " + F(10, "9") + " - " + C(0, "maj9"), role: zh ? "bVImaj7 · 梦幻" : "bVImaj7" },
                { chord: F(3, "maj7"), formula: C(0, "maj7") + " - " + F(3, "maj7") + " - " + F(8, "maj7"), role: zh ? "bIIImaj7 · Coltrane" : "bIIImaj7" },
                { chord: F(1, "maj7"), formula: C(0, "maj9") + " - " + F(1, "maj7") + " - " + C(0, "maj9"), role: zh ? "bIImaj7 · 色彩" : "bIImaj7" },
                { chord: C(11, "m7b5"), formula: C(11, "m7b5") + " - " + C(4, "7b9") + " - " + C(9, "m9"), role: zh ? "viiø7 · 小ii-V" : "viiø7" },
                { chord: C(5, "maj7#11"), formula: C(0, "maj9") + " - " + C(5, "maj7#11") + " - " + C(0, "maj9"), role: zh ? "IV#11 · Lydian" : "IV#11" },
                { chord: C(2, "m11"), formula: C(2, "m11") + " - " + C(7, "7sus4") + " - " + C(0, "maj9"), role: zh ? "ii11 · 都市爵士" : "ii11" },
                { chord: C(9, "m11"), formula: C(0, "maj9") + " - " + C(9, "m11") + " - " + C(5, "maj9"), role: zh ? "vi11 · 氛围" : "vi11" },
                { chord: C(7, "7#5"), formula: C(2, "m9") + " - " + C(7, "7#5") + " - " + C(0, "maj9"), role: zh ? "V7#5 · 增属" : "V7#5" }
            ];
        }
    } else {
        if (!jazz) {
            raw = [
                { chord: C(8, ""), formula: I + " - " + C(8, "") + " - " + C(3, "") + " - " + C(10, ""), role: zh ? "bVI · 6-4-1-5" : "bVI · 6-4-1-5" },
                { chord: C(3, ""), formula: I + " - " + C(8, "") + " - " + C(3, "") + " - " + C(10, ""), role: zh ? "bIII · 关系大" : "bIII · Rel I" },
                { chord: C(10, ""), formula: I + " - " + C(10, "") + " - " + C(8, "") + " - " + C(10, ""), role: zh ? "bVII · 6-5-4-5" : "bVII · Anthem" },
                { chord: C(5, "m"), formula: I + " - " + C(5, "m") + " - " + C(7, "7") + " - " + I, role: zh ? "iv · 小调核心" : "iv · Subdom" },
                { chord: C(7, "7"), formula: I + " - " + C(5, "m") + " - " + C(7, "7") + " - " + I, role: zh ? "V7 · 张力回主" : "V7 · Resolve" },
                { chord: C(7, "m"), formula: I + " - " + C(7, "m") + " - " + C(5, "m") + " - " + I, role: zh ? "v · 流行下行" : "v · Soft v" },
                { chord: C(0, "m", 10), formula: I + " - " + C(0, "m", 10) + " - " + C(8, "") + " - " + C(7, ""), role: zh ? "i/b7 · 下行低音" : "i/b7 · Walk" },
                { chord: C(10, "", 2), formula: I + " - " + C(10, "", 2) + " - " + C(3, "") + " - " + C(5, "m"), role: zh ? "bVII/3 · 顺阶" : "bVII/3" },
                { chord: C(8, "maj7"), formula: I + " - " + C(8, "maj7") + " - " + C(5, "m7") + " - " + C(7, "7"), role: zh ? "bVImaj7 · 抒情" : "bVImaj7" },
                { chord: C(3, "maj7"), formula: I + " - " + C(3, "maj7") + " - " + C(8, "maj7") + " - " + C(7, "7"), role: zh ? "bIIImaj7" : "bIIImaj7" },
                { chord: C(5, "m7"), formula: C(0, "m7") + " - " + C(5, "m7") + " - " + C(10, "7") + " - " + C(3, "maj7"), role: zh ? "iv7 · 流行循环" : "iv7" },
                { chord: C(7, "sus4"), formula: C(5, "m") + " - " + C(7, "sus4") + " - " + C(7, "") + " - " + I, role: zh ? "Vsus4 · 悬停" : "Vsus4" },
                { chord: C(5, ""), formula: I + " - " + C(5, "") + " - " + C(10, "") + " - " + I, role: zh ? "IV · 多利亚亮" : "IV · Dorian" },
                { chord: C(2, "m7b5"), formula: I + " - " + C(2, "m7b5") + " - " + C(7, "7") + " - " + I, role: zh ? "iiø7 · 悲情转折" : "iiø7" },
                { chord: C(10, "7"), formula: C(5, "m7") + " - " + C(10, "7") + " - " + C(3, "maj7"), role: zh ? "bVII7 · 推关系大" : "bVII7" },
                { chord: C(5, "m6"), formula: I + " - " + C(5, "m6") + " - " + I, role: zh ? "iv6 · 忧郁色彩" : "iv6" },
                { chord: C(0, "m9"), formula: C(0, "m9") + " - " + C(8, "maj7") + " - " + C(5, "m7") + " - " + C(7, "sus4"), role: zh ? "im9 · 氛围" : "im9" },
                { chord: F(1, ""), formula: I + " - " + F(1, "") + " - " + C(7, "") + " - " + I, role: zh ? "bII · 电影史诗" : "bII · Epic" },
                { chord: C(0, ""), formula: I + " - " + C(5, "m") + " - " + C(7, "") + " - " + C(0, ""), role: zh ? "I · 皮卡第大三" : "I · Picardy" },
                { chord: C(11, "dim7"), formula: I + " - " + C(11, "dim7") + " - " + I, role: zh ? "vii°7 · 戏剧张力" : "vii°7" },
                { chord: C(2, "7"), formula: I + " - " + C(2, "7") + " - " + C(7, "7") + " - " + I, role: zh ? "II7 · 重属推进" : "II7" },
                { chord: F(1, "maj7"), formula: I + " - " + F(1, "maj7") + " - " + C(7, "7") + " - " + I, role: zh ? "bIImaj7 · 弗里吉" : "bIImaj7" },
                { chord: C(6, "dim7"), formula: C(5, "m") + " - " + C(6, "dim7") + " - " + C(7, "7"), role: zh ? "#iv°7 · 经过减" : "#iv°7" },
                { chord: C(0, "m6"), formula: I + " - " + C(5, "m") + " - " + C(0, "m6"), role: zh ? "im6 · 电影收束" : "im6" }
            ];
        } else {
            raw = [
                { chord: C(2, "m7b5"), formula: C(2, "m7b5") + " - " + C(7, "7b9") + " - " + C(0, "m9"), role: zh ? "iiø7 · 小调ii-V" : "iiø7 · ii-V" },
                { chord: C(7, "7b9"), formula: C(2, "m7b5") + " - " + C(7, "7b9") + " - " + C(0, "m9"), role: zh ? "V7b9 · 爵士属" : "V7b9 · Jazz" },
                { chord: C(0, "m9"), formula: C(0, "m9") + " - " + C(5, "m9") + " - " + C(10, "9") + " - " + C(3, "maj9"), role: zh ? "im9 · Neo-Soul" : "im9 · Soul" },
                { chord: C(5, "m9"), formula: C(0, "m9") + " - " + C(5, "m9") + " - " + C(7, "7b9"), role: zh ? "iv9 · 现代下属" : "iv9" },
                { chord: C(8, "maj9"), formula: C(0, "m9") + " - " + C(8, "maj9") + " - " + C(7, "7b9"), role: zh ? "bVImaj9 · 抒情" : "bVImaj9" },
                { chord: C(3, "maj9"), formula: C(5, "m9") + " - " + C(10, "13") + " - " + C(3, "maj9"), role: zh ? "bIIImaj9" : "bIIImaj9" },
                { chord: C(10, "9"), formula: C(0, "m9") + " - " + C(10, "9") + " - " + C(8, "maj9"), role: zh ? "bVII9 · R&B" : "bVII9" },
                { chord: C(0, "m11"), formula: C(0, "m11") + " - " + C(5, "m11") + " - " + C(7, "7sus4"), role: zh ? "im11 · 氛围" : "im11" },
                { chord: C(5, "9"), formula: C(0, "m9") + " - " + C(5, "9") + " - " + C(0, "m9"), role: zh ? "IV9 · 多利亚放克" : "IV9 · Funk" },
                { chord: C(0, "m6"), formula: C(0, "m6") + " - " + C(2, "m7b5") + " - " + C(7, "7b9"), role: zh ? "im6 · 爵士小主" : "im6" },
                { chord: F(1, "maj7"), formula: C(0, "m9") + " - " + F(1, "maj7") + " - " + C(7, "7b9"), role: zh ? "bIImaj7 · 拿波里" : "bIImaj7" },
                { chord: C(9, "m7b5"), formula: C(0, "m9") + " - " + C(9, "m7b5") + " - " + C(8, "maj7"), role: zh ? "viø7 · 旋律小" : "viø7" },
                { chord: C(0, "9"), formula: C(0, "m9") + " - " + C(0, "9") + " - " + C(5, "m9"), role: zh ? "V9/iv · 副属" : "V9/iv" },
                { chord: C(3, "7"), formula: C(0, "m9") + " - " + C(3, "7") + " - " + C(8, "maj9"), role: zh ? "V7/bVI · 副属" : "V7/bVI" },
                { chord: C(2, "9"), formula: C(0, "m9") + " - " + C(2, "9") + " - " + C(7, "13"), role: zh ? "V9/V · 重属" : "V9/V" },
                { chord: C(8, "7"), formula: C(0, "m9") + " - " + C(8, "7") + " - " + C(7, "7b9"), role: zh ? "bVI7 · 半音推属" : "bVI7" },
                { chord: F(1, "7"), formula: C(2, "m7b5") + " - " + F(1, "7") + " - " + C(0, "m9"), role: zh ? "bII7 · 三全音代" : "bII7 · SubV" },
                { chord: C(7, "7#5"), formula: C(2, "m7b5") + " - " + C(7, "7#5") + " - " + C(0, "m9"), role: zh ? "V7#5 · 增属" : "V7#5" },
                { chord: C(11, "dim7"), formula: C(0, "m9") + " - " + C(11, "dim7") + " - " + C(0, "m9"), role: zh ? "vii°7 · 导七" : "vii°7" },
                { chord: C(6, "dim7"), formula: C(5, "m7") + " - " + C(6, "dim7") + " - " + C(7, "7"), role: zh ? "#iv°7 · 经过减" : "#iv°7" },
                { chord: C(5, "m11"), formula: C(0, "m11") + " - " + C(5, "m11") + " - " + C(10, "9"), role: zh ? "iv11 · Neo-Soul" : "iv11" },
                { chord: C(7, "7sus4"), formula: C(5, "m9") + " - " + C(7, "7sus4") + " - " + C(0, "m9"), role: zh ? "V7sus4 · 柔和" : "V7sus4" },
                { chord: C(8, "maj7#11"), formula: C(0, "m9") + " - " + C(8, "maj7#11") + " - " + C(0, "m9"), role: zh ? "bVI#11 · 电影" : "bVI#11" },
                { chord: C(0, "maj9"), formula: C(2, "m7b5") + " - " + C(7, "7b9") + " - " + C(0, "maj9"), role: zh ? "Imaj9 · 皮卡第" : "Imaj9" }
            ];
        }
    }

    var out = [];
    for (var i = 0; i < raw.length && i < kProgSlotCount; i++) {
        out.push({
            chord: raw[i].chord,
            formula: raw[i].formula,
            role: raw[i].role,
            tier: classifyHarmonicTier(raw[i].chord, rootPc, isMinor, i, raw.length)
        });
    }
    return out;
}

// 算法 3 & Tab 4 共享：色彩和声动态轨迹推荐引擎（mode: 0明朗 1深邃 2增张 3释放）
function buildColorTrajectorySlots(refChord, refRoot, refMinor, colorMode, complexity, zh, maxCount) {
    var base = refChord || parseChordFull(noteName(refRoot, preferFlatsForKey(refRoot, refMinor)) + (refMinor ? "m" : ""));
    var flat = preferFlatsForKey(refRoot, refMinor);
    var limit = maxCount || kProgSlotCount;

    var templates = (complexity === 0)
        ? [
            { suf: "", iv: [0, 4, 7] },
            { suf: "m", iv: [0, 3, 7] },
            { suf: "maj7", iv: [0, 4, 7, 11] },
            { suf: "m7", iv: [0, 3, 7, 10] },
            { suf: "7", iv: [0, 4, 7, 10] },
            { suf: "9", iv: [0, 4, 7, 10, 2] },
            { suf: "sus4", iv: [0, 5, 7] },
            { suf: "sus2", iv: [0, 2, 7] },
            { suf: "add9", iv: [0, 4, 7, 2] },
            { suf: "6", iv: [0, 4, 7, 9] },
            { suf: "m7b5", iv: [0, 3, 6, 10] },
            { suf: "7b9", iv: [0, 4, 7, 10, 1] },
            { suf: "7#5", iv: [0, 4, 8, 10] },
            { suf: "dim7", iv: [0, 3, 6, 9] },
            { suf: "aug", iv: [0, 4, 8] }
        ]
        : [
            { suf: "maj7", iv: [0, 4, 7, 11] },
            { suf: "maj9", iv: [0, 4, 7, 11, 2] },
            { suf: "maj7#11", iv: [0, 4, 7, 11, 6] },
            { suf: "m7", iv: [0, 3, 7, 10] },
            { suf: "m9", iv: [0, 3, 7, 10, 2] },
            { suf: "7", iv: [0, 4, 7, 10] },
            { suf: "9", iv: [0, 4, 7, 10, 2] },
            { suf: "13", iv: [0, 4, 7, 10, 2, 9] },
            { suf: "7sus4", iv: [0, 5, 7, 10] },
            { suf: "7b9", iv: [0, 4, 7, 10, 1] },
            { suf: "7#5", iv: [0, 4, 8, 10] },
            { suf: "m7b5", iv: [0, 3, 6, 10] },
            { suf: "dim7", iv: [0, 3, 6, 9] },
            { suf: "m6", iv: [0, 3, 7, 9] },
            { suf: "6", iv: [0, 4, 7, 9] },
            { suf: "aug", iv: [0, 4, 8] }
        ];

    var scored = [];
    for (var r = 0; r < 12; r++) {
        for (var t = 0; t < templates.length; t++) {
            var tpl = templates[t];
            var useF = flat || (signedFifthDelta(refRoot, r) < 0);
            var name = musicalNoteName(r, useF) + tpl.suf;
            if (name.toLowerCase() === base.clean.toLowerCase()) continue;
            var cand = parseChordFull(name);
            if (!cand) continue;
            // 排除与基准和弦音高集合完全相同的等音异名和弦（如 Ab+ 与 Abaug / Caug）
            if (cand.mask === base.mask) continue;

            var tr = analyzeChordTransition(base, cand, refRoot, refMinor);
            var dW = tr.deltaTemp;
            var dT = tr.deltaTension;
            // 音乐性平滑度：鼓励共同音连接、小半音声部移动，并对过远的五度圈跳跃施加温和阻尼
            var farPenalty = (tr.fifthJump > 3) ? ((tr.fifthJump - 3) * 18) : 0;
            var smoothBonus = tr.commonCount * 18 - tr.voiceLeading * 5 - farPenalty;
            var score = 0;

            if (colorMode === 0) {
                // 明朗：追求温度上升且音色明亮通透、连接自然
                score = Math.min(dW, 70) * 1.45 + tr.to.temperature * 0.55 - Math.max(0, tr.to.tension - 52) * 1.2 + smoothBonus;
                if (dW <= 2) score -= 45;
            } else if (colorMode === 1) {
                // 深邃：优先同调小和弦与近关系冷色借用（iv / ii / vi / bVI / bIII / bII）
                score = Math.min(-dW, 75) * 1.35 + Math.min(-tr.to.temperature, 70) * 0.55 - Math.max(0, tr.to.tension - 58) * 1.1 + smoothBonus;
                if (dW >= -2) score -= 45;
            } else if (colorMode === 2) {
                // 增张：平滑衡量目标张力与变化量，兼顾属七/降九/增属/半减/减七，避免高张起点下仅剩单一后缀
                var clampedDt = Math.max(-12, Math.min(dT, 45));
                score = clampedDt * 1.15 + Math.min(tr.to.tension, 84) * 0.95 + tr.to.fifthSpan * 4 + smoothBonus;
                if (tr.to.tension < 42) score -= 55;
            } else {
                // 释放：追求低张力高谐和、五度下行解决（V->I 优先落在大三/大七/大九/小七）或强共同音平稳落脚
                var isStableTonic = (cand.quality === "maj" || cand.quality === "min") && !cand.isDom7;
                var fifthResolve = (mod12(base.root + 5) === cand.root) ? (isStableTonic ? 56 : 36) : ((mod12(base.root + 11) === cand.root && isStableTonic) ? 30 : 0);
                var diatonicNear = (Math.abs(tr.to.fifthBias) <= 2.2) ? 16 : 0;
                score = Math.min(-dT, 45) * 1.4 + tr.to.consonance * 1.1 + fifthResolve + diatonicNear + smoothBonus;
                if (tr.to.tension > 45) score -= 45;
            }

            var mood = colorMoodLabel(tr.to, zh);
            var candNotes = maskToNoteList(cand.mask, useF);
            var formula = base.clean + " -> " + name + "   (" + candNotes + ")";
            var modeTag = (colorMode === 0)
                ? (zh ? "↗ 明朗" : "Warm+")
                : (colorMode === 1)
                    ? (zh ? "↘ 深邃" : "Cool-")
                    : (colorMode === 2)
                        ? (zh ? "↑ 增张" : "Tense+")
                        : (zh ? "↓ 释放" : "Resolve");
            var role = modeTag + " · " + mood;

            scored.push({
                chord: name,
                formula: formula,
                role: role,
                tier: tr.to.colorTier,
                score: score,
                root: r,
                suf: tpl.suf,
                mask: cand.mask
            });
        }
    }

    scored.sort(function (a, b) { return b.score - a.score; });

    var out = [];
    var rootCount = {};
    var sufCount = {};
    var seenMask = {};
    var maxPerRoot = (limit <= 12) ? 1 : 2;
    var maxPerSuf = (limit <= 12) ? 2 : 4;
    for (var i = 0; i < scored.length && out.length < limit; i++) {
        var s = scored[i];
        // 对称和弦（如 dim7 / aug）按 12-bit 音高集合去重，杜绝 4 个等音减七刷屏
        if (seenMask[s.mask]) continue;
        if ((rootCount[s.root] || 0) >= maxPerRoot) continue;
        if ((sufCount[s.suf] || 0) >= maxPerSuf) continue;
        seenMask[s.mask] = true;
        rootCount[s.root] = (rootCount[s.root] || 0) + 1;
        sufCount[s.suf] = (sufCount[s.suf] || 0) + 1;
        out.push(s);
    }
    // 若多样性过滤后略少于 limit，保持 mask 去重与适度后缀上限补齐
    if (out.length < limit) {
        var fallbackMaxSuf = (limit <= 12) ? 3 : 6;
        for (var j = 0; j < scored.length && out.length < limit; j++) {
            var s2 = scored[j];
            if (seenMask[s2.mask]) continue;
            if ((sufCount[s2.suf] || 0) >= fallbackMaxSuf) continue;
            seenMask[s2.mask] = true;
            sufCount[s2.suf] = (sufCount[s2.suf] || 0) + 1;
            out.push(s2);
        }
    }
    return out;
}

// 邻近模式：4 层同心弧 = 26 节点（内圈 5 + 次内 6 + 中外 7 + 外圈 8），支持和声距离 & 色彩极坐标双视角
function buildProximityArcSlots(refChord, rootPc, isMinor, complexity, proxMode) {
    var flat = preferFlatsForKey(rootPc, isMinor);
    var C = function (off, suf, bassOff) { return buildChord(rootPc, off, suf, flat, bassOff); };
    var F = function (off, suf, bassOff) { return buildChord(rootPc, off, suf, true, bassOff); };
    var jazz = (complexity === 1);

    if (proxMode === 1) {
        // 色彩极坐标模式：极径 r = 空间张力（4层内低→外高），极角 θ = 色彩温度（每层左极冷→右极暖）
        var poolTpls = jazz
            ? [
                { suf: "maj9", iv: [0, 4, 7, 11, 2] }, { suf: "m9", iv: [0, 3, 7, 10, 2] },
                { suf: "maj7", iv: [0, 4, 7, 11] }, { suf: "m7", iv: [0, 3, 7, 10] },
                { suf: "6", iv: [0, 4, 7, 9] }, { suf: "m6", iv: [0, 3, 7, 9] },
                { suf: "7sus4", iv: [0, 5, 7, 10] }, { suf: "9", iv: [0, 4, 7, 10, 2] },
                { suf: "13", iv: [0, 4, 7, 10, 2, 9] }, { suf: "7b9", iv: [0, 4, 7, 10, 1] },
                { suf: "m7b5", iv: [0, 3, 6, 10] }, { suf: "dim7", iv: [0, 3, 6, 9] },
                { suf: "aug", iv: [0, 4, 8] }
            ]
            : [
                { suf: "", iv: [0, 4, 7] }, { suf: "m", iv: [0, 3, 7] },
                { suf: "sus4", iv: [0, 5, 7] }, { suf: "sus2", iv: [0, 2, 7] },
                { suf: "maj7", iv: [0, 4, 7, 11] }, { suf: "m7", iv: [0, 3, 7, 10] },
                { suf: "7", iv: [0, 4, 7, 10] }, { suf: "add9", iv: [0, 4, 7, 2] },
                { suf: "m7b5", iv: [0, 3, 6, 10] }, { suf: "dim", iv: [0, 3, 6] },
                { suf: "aug", iv: [0, 4, 8] }
            ];
        var baseClean = refChord ? refChord.clean.toLowerCase() : "";
        var all = [];
        var seenRootQuality = {};
        for (var r = 0; r < 12; r++) {
            var useF = flat || (signedFifthDelta(rootPc, r) < 0);
            for (var t = 0; t < poolTpls.length; t++) {
                var nm = musicalNoteName(r, useF) + poolTpls[t].suf;
                if (nm.toLowerCase() === baseClean) continue;
                var info = analyzeChordColor(nm, rootPc, isMinor);
                var tr = refChord ? analyzeChordTransition(refChord, info.parsed, rootPc, isMinor) : null;
                var rel = tr ? (tr.commonCount * 10 - tr.voiceLeading * 2 - Math.abs(info.fifthBias) * 3) : 0;
                all.push({
                    chord: nm,
                    tension: info.tension,
                    temperature: info.temperature,
                    tier: info.colorTier,
                    rel: rel,
                    root: r
                });
            }
        }
        // 按 4 档张力区间挑出最具代表性的 5 / 6 / 7 / 8 个节点，并在每圈内按温度从左(冷)到右(暖)排序
        var ringLimits = [
            { count: 5, minT: 0, maxT: 28 },
            { count: 6, minT: 28, maxT: 48 },
            { count: 7, minT: 48, maxT: 68 },
            { count: 8, minT: 68, maxT: 101 }
        ];
        var usedChord = {};
        var polarOut = [];
        for (var rg = 0; rg < ringLimits.length; rg++) {
            var lim = ringLimits[rg];
            var bucket = [];
            for (var ai = 0; ai < all.length; ai++) {
                var it = all[ai];
                if (usedChord[it.chord]) continue;
                if (it.tension >= lim.minT && it.tension < lim.maxT) {
                    bucket.push(it);
                }
            }
            // 不足则从剩余中最接近区间中值的候选中补齐
            if (bucket.length < lim.count) {
                var midT = (lim.minT + lim.maxT) * 0.5;
                var fallback = [];
                for (var fi = 0; fi < all.length; fi++) {
                    if (!usedChord[all[fi].chord]) fallback.push(all[fi]);
                }
                fallback.sort(function (a, b) {
                    return Math.abs(a.tension - midT) - Math.abs(b.tension - midT);
                });
                for (var fk = 0; fk < fallback.length && bucket.length < lim.count * 2; fk++) {
                    bucket.push(fallback[fk]);
                }
            }
            bucket.sort(function (a, b) { return b.rel - a.rel; });
            var picked = [];
            var rCnt = {};
            for (var bi = 0; bi < bucket.length && picked.length < lim.count; bi++) {
                var bItem = bucket[bi];
                if (usedChord[bItem.chord]) continue;
                rCnt[bItem.root] = (rCnt[bItem.root] || 0) + 1;
                if (rCnt[bItem.root] > 2) continue;
                usedChord[bItem.chord] = true;
                picked.push(bItem);
            }
            // 极角由左到右：低温(冷色) → 高温(暖色)
            picked.sort(function (a, b) { return a.temperature - b.temperature; });
            for (var pi = 0; pi < picked.length; pi++) {
                polarOut.push({ chord: picked[pi].chord, tier: picked[pi].tier });
            }
        }
        return polarOut;
    }

    // 和声距离模式（Cubase 16 经典 4 层扩散：左偏下属，右偏属，由内向外顺阶→延留→副属→远关系借用）
    var names;
    if (!isMinor) {
        if (!jazz) {
            names = [
                // Ring 0 (5): 最亲近顺阶核心 (ii, IV, I, V, vi)
                C(2, "m"), C(5, ""), C(0, ""), C(7, ""), C(9, "m"),
                // Ring 1 (6): 顺阶七和弦与柔和延留
                C(2, "m7"), C(5, "maj7"), C(0, "maj7"), C(7, "sus4"), C(7, "7"), C(4, "m"),
                // Ring 2 (7): 关系小七、挂留、常用借用与副属
                C(5, "m"), F(10, ""), C(5, "6"), C(0, "add9"), C(9, "m7"), C(4, "m7"), C(2, "7"),
                // Ring 3 (8): 色彩平行借用、副属、减七与三全音代
                F(3, ""), F(8, ""), C(2, "m7b5"), C(4, "7"), C(9, "7"), C(11, "dim"), F(1, "7"), C(6, "dim7")
            ];
        } else {
            names = [
                C(2, "m9"), C(5, "maj9"), C(0, "maj9"), C(7, "13"), C(9, "m9"),
                C(2, "m11"), C(5, "6"), C(0, "6"), C(7, "7sus4"), C(7, "9"), C(4, "m7"),
                C(5, "m9"), F(10, "9"), C(5, "maj7#11"), C(0, "9"), C(9, "m11"), C(11, "m7b5"), C(2, "9"),
                F(3, "maj7"), F(8, "maj7"), F(1, "maj7"), C(4, "7b9"), C(9, "7b9"), C(7, "7#5"), F(1, "7"), C(6, "m7b5")
            ];
        }
    } else {
        if (!jazz) {
            names = [
                // Ring 0 (5): 小调最亲近顺阶 (iv, bVI, i, V, bIII)
                C(5, "m"), C(8, ""), C(0, "m"), C(7, ""), C(3, ""),
                // Ring 1 (6): 小调七和弦与自然属/降七
                C(5, "m7"), C(8, "maj7"), C(0, "m7"), C(7, "sus4"), C(7, "7"), C(10, ""),
                // Ring 2 (7): 多利亚/半减/关系大七/软小属
                C(2, "m7b5"), C(5, "m6"), C(5, ""), C(3, "maj7"), C(10, "7"), C(7, "m"), C(0, ""),
                // Ring 3 (8): 拿波里、导七、副属与三全音代
                F(1, ""), F(1, "maj7"), C(9, "m7b5"), C(0, "7"), C(2, "7"), C(3, "7"), C(11, "dim7"), F(1, "7")
            ];
        } else {
            names = [
                C(5, "m9"), C(8, "maj9"), C(0, "m9"), C(7, "7b9"), C(3, "maj9"),
                C(5, "m11"), C(8, "6"), C(0, "m11"), C(7, "7sus4"), C(7, "13"), C(10, "9"),
                C(2, "m7b5"), C(5, "9"), C(0, "m6"), C(3, "6"), C(10, "13"), C(7, "m7"), C(0, "maj9"),
                F(1, "maj7"), C(9, "m7b5"), C(0, "9"), C(2, "9"), C(3, "7"), C(7, "7#5"), C(11, "dim7"), F(1, "7")
            ];
        }
    }

    var out = [];
    // 前 5 个深翠绿(0)，次 6 个亮草绿(1)，次 7 个暖金/冷青(2/5)，外 8 个琥珀/珊瑚红/冷青(3/4/5)
    for (var i = 0; i < names.length && i < kProxSlotCount; i++) {
        var tier = 0;
        if (i < 5) {
            tier = 0;
        } else if (i < 11) {
            tier = 1;
        } else if (i < 18) {
            var cInfo = analyzeChordColor(names[i], rootPc, isMinor);
            tier = (cInfo.temperature <= -24) ? 5 : 2;
        } else {
            var cInfo2 = analyzeChordColor(names[i], rootPc, isMinor);
            tier = (cInfo2.tension >= 66) ? 4 : ((cInfo2.temperature <= -28) ? 5 : 3);
        }
        out.push({ chord: names[i], tier: tier });
    }
    return out;
}

// 完整 360° 圆形五度圈：12 外圈大调 + 12 内圈关系小调 + 大小调联动 7 顺阶速选与动态级数
function buildFullCofWheel(cofCenterIndex, voicingMode, isMinor, zh) {
    var majOut = [];
    var minOut = [];
    for (var i = 0; i < kCofWheelCount; i++) {
        var idx = mod12(cofCenterIndex + i);
        var majRoot = kCofMajNames[idx];
        var minBase = kCofMinNames[idx];

        var majChord = majRoot;
        var minChord = minBase;
        if (voicingMode === 1) {
            majChord = majRoot + (i === 1 ? "7" : "maj7");
            minChord = minBase + "7";
        } else if (voicingMode === 2) {
            majChord = majRoot + (i === 1 ? "9" : "add9");
            minChord = minBase + "9";
        } else if (voicingMode === 3) {
            majChord = majRoot + "sus4";
            minChord = minBase.slice(0, -1) + "sus2";
        }
        majOut.push(majChord);
        minOut.push(minChord);
    }

    var majTonicPc = kCofOrder[cofCenterIndex];
    var minTonicPc = mod12(majTonicPc + 9); // 12 点位关系小调（如 C -> Am）
    var diaOut = [];
    var diaDegs = [];
    var titleStr = "";

    if (!isMinor) {
        var flatM = preferFlatsForKey(majTonicPc, false);
        var diaOffsets = [0, 2, 4, 5, 7, 9, 11];
        var diaSufs = (voicingMode === 0)
            ? ["", "m", "m", "", "", "m", "dim"]
            : (voicingMode === 1)
                ? ["maj7", "m7", "m7", "maj7", "7", "m7", "m7b5"]
                : (voicingMode === 2)
                    ? ["add9", "m9", "m7", "maj9", "9", "m9", "m7b5"]
                    : ["sus4", "sus2", "m7", "sus2", "sus4", "m7", "dim"];
        diaDegs = ["I", "ii", "iii", "IV", "V", "vi", "vii°"];
        for (var d = 0; d < kCofDiaCount; d++) {
            diaOut.push(buildChord(majTonicPc, diaOffsets[d], diaSufs[d], flatM));
        }
        titleStr = zh
            ? (kCofMajNames[cofCenterIndex] + " 大调 · 顺阶")
            : (kCofMajNames[cofCenterIndex] + " Major");
    } else {
        var flatm = preferFlatsForKey(minTonicPc, true);
        var minOffsets = [0, 2, 3, 5, 7, 8, 10];
        var minSufs = (voicingMode === 0)
            ? ["m", "dim", "", "m", "m", "", ""]
            : (voicingMode === 1)
                ? ["m7", "m7b5", "maj7", "m7", "7", "maj7", "7"]
                : (voicingMode === 2)
                    ? ["m9", "m7b5", "maj9", "m9", "7b9", "maj9", "9"]
                    : ["sus2", "dim", "sus2", "sus4", "sus4", "maj7", "sus4"];
        diaDegs = ["i", "ii°", "bIII", "iv", (voicingMode === 1 || voicingMode === 2 ? "V7" : "v"), "bVI", "bVII"];
        for (var dm = 0; dm < kCofDiaCount; dm++) {
            diaOut.push(buildChord(minTonicPc, minOffsets[dm], minSufs[dm], flatm));
        }
        titleStr = zh
            ? (kCofMinNames[cofCenterIndex] + " 小调 · 顺阶")
            : (kCofMinNames[cofCenterIndex] + " Minor");
    }

    return {
        maj: majOut,
        min: minOut,
        dia: diaOut,
        diaDegs: diaDegs,
        title: titleStr,
        hub: isMinor
            ? (kCofMinNames[cofCenterIndex] + " / " + kCofMajNames[cofCenterIndex])
            : (kCofMajNames[cofCenterIndex] + " / " + kCofMinNames[cofCenterIndex])
    };
}

function defaultState() {
    return {
        schema: kCurrentStateSchema,
        followScale: false,
        rootMark: false,
        outOfScaleAlert: false,
        scaleDegreeMode: 0,
        lastDegreeStyle: 1,
        scaleSource: 0,
        customRoot: 0,
        customScaleIndex: 0,
        pianoRollTheme: 0,
        lastLightTheme: 1,
        lockPlayheadBarOnTempo: true,
        autoPinMode: 0,
        seq: 0
    };
}

function readState() {
    var state = defaultState();
    var fileSchema = 1;
    var fileExisted = false;
    var hasThemeField = false;
    var legacyLightRoll = false;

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
                    fileSchema = clampInt(val, 1, 99, 1);
                } else if (key === "followScale") {
                    state.followScale = (val !== "0" && val !== "false");
                } else if (key === "rootMark") {
                    state.rootMark = (val !== "0" && val !== "false");
                } else if (key === "outOfScaleAlert") {
                    state.outOfScaleAlert = (val !== "0" && val !== "false");
                } else if (key === "scaleDegreeMode") {
                    state.scaleDegreeMode = clampInt(val, 0, 2, 0);
                } else if (key === "lastDegreeStyle") {
                    state.lastDegreeStyle = clampInt(val, 1, 2, 1);
                } else if (key === "scaleSource") {
                    state.scaleSource = clampInt(val, 0, 2, 0);
                } else if (key === "customRoot") {
                    state.customRoot = clampInt(val, 0, 11, 0);
                } else if (key === "customScaleIndex") {
                    state.customScaleIndex = clampInt(val, 0, kScalePresets.length - 1, 0);
                } else if (key === "pianoRollTheme") {
                    state.pianoRollTheme = clampInt(val, 0, 3, 0);
                    hasThemeField = true;
                } else if (key === "lastLightTheme") {
                    state.lastLightTheme = clampInt(val, 1, 3, 1);
                } else if (key === "lightRoll") {
                    legacyLightRoll = (val !== "0" && val !== "false");
                } else if (key === "lockPlayheadBarOnTempo") {
                    state.lockPlayheadBarOnTempo = (val !== "0" && val !== "false");
                } else if (key === "autoPinMode") {
                    state.autoPinMode = clampInt(val, 0, 2, 0);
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

    if (!fileExisted || fileSchema < 2) {
        state.schema = kCurrentStateSchema;
        state.followScale = false;
        state.pianoRollTheme = 0;
        return { state: state, needsMigration: true };
    }

    if (!hasThemeField) {
        state.pianoRollTheme = legacyLightRoll ? 1 : 0;
    }
    if (state.pianoRollTheme >= 1 && state.pianoRollTheme <= 3) {
        state.lastLightTheme = state.pianoRollTheme;
    }
    if (state.scaleDegreeMode >= 1 && state.scaleDegreeMode <= 2) {
        state.lastDegreeStyle = state.scaleDegreeMode;
    }
    if (fileSchema < 4) {
        state.outOfScaleAlert = false;
        state.scaleDegreeMode = 0;
        state.scaleSource = 0;
    }
    if (fileSchema < 5) {
        state.autoPinMode = 0;
    }

    var needsMigration = (fileSchema < kCurrentStateSchema);
    state.schema = kCurrentStateSchema;
    return { state: state, needsMigration: needsMigration };
}

function writeState(state) {
    state.schema = kCurrentStateSchema;
    state.pianoRollTheme = clampInt(state.pianoRollTheme, 0, 3, 0);
    if (state.pianoRollTheme >= 1 && state.pianoRollTheme <= 3) {
        state.lastLightTheme = state.pianoRollTheme;
    } else {
        state.lastLightTheme = clampInt(state.lastLightTheme, 1, 3, 1);
    }
    state.scaleDegreeMode = clampInt(state.scaleDegreeMode, 0, 2, 0);
    if (state.scaleDegreeMode >= 1 && state.scaleDegreeMode <= 2) {
        state.lastDegreeStyle = state.scaleDegreeMode;
    } else {
        state.lastDegreeStyle = clampInt(state.lastDegreeStyle, 1, 2, 1);
    }
    state.scaleSource = clampInt(state.scaleSource, 0, 2, 0);
    state.customRoot = clampInt(state.customRoot, 0, 11, 0);
    state.customScaleIndex = clampInt(state.customScaleIndex, 0, kScalePresets.length - 1, 0);
    var customMask = presetMaskForIndex(state.customScaleIndex);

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
            writer.writeLine("outOfScaleAlert=" + (state.outOfScaleAlert ? "1" : "0"));
            writer.writeLine("scaleDegreeMode=" + state.scaleDegreeMode);
            writer.writeLine("lastDegreeStyle=" + state.lastDegreeStyle);
            writer.writeLine("scaleSource=" + state.scaleSource);
            writer.writeLine("customRoot=" + state.customRoot);
            writer.writeLine("customScaleIndex=" + state.customScaleIndex);
            writer.writeLine("customScaleMask=" + customMask);
            writer.writeLine("pianoRollTheme=" + state.pianoRollTheme);
            writer.writeLine("lastLightTheme=" + state.lastLightTheme);
            writer.writeLine("lockPlayheadBarOnTempo=" + (state.lockPlayheadBarOnTempo ? "1" : "0"));
            writer.writeLine("autoPinMode=" + clampInt(state.autoPinMode, 0, 2, 0));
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

function themeLabel(theme) {
    if (g_isChineseUI) {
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

function scaleSourceLabel(src) {
    if (g_isChineseUI) {
        if (src === 1) return "锁定参考音阶";
        if (src === 2) return "跟随和弦轨";
        return "宿主调式";
    }
    if (src === 1) return "Locked Scale";
    if (src === 2) return "Chord Track";
    return "Host Scale";
}

function ScaleAssistantService() {
    this.isSyncingParams = false;
    this.langZhParam = null;
    this.followScaleParam = null;
    this.rootMarkParam = null;
    this.outOfScaleAlertParam = null;
    this.scaleDegreesEnabledParam = null;
    this.scaleDegreeStyleParam = null;
    this.scaleSourceParam = null;
    this.isCustomScaleModeParam = null;
    this.customRootParam = null;
    this.customScaleParam = null;
    this.pianoRollThemeParam = null;
    this.lockPlayheadBarOnTempoParam = null;
    this.autoPinModeParam = null;

    this.caRefRoot = 0;
    this.caRefMinor = false;
    this.caRefChord = parseChordFull("C");
    this.caPrevChord = null;
    this.caActiveChord = parseChordFull("C");
    this.caInferredScales = [];
    this.caCofCenter = 0;

    this.caTabParam = null;
    this.caIsAssistantParam = null;
    this.caAlgoParam = null;
    this.caListSubBarModeParam = null;
    this.caCadenceTypeParam = null;
    this.caColorModeParam = null;
    this.caComplexityParam = null;
    this.caProxModeParam = null;
    this.caCofVoiceParam = null;
    this.caCofPrevParam = null;
    this.caCofNextParam = null;
    this.caCofHubTxtParam = null;
    this.caCofTitleTxtParam = null;
    this.caRefMinorParam = null;
    this.caRefLabelParam = null;
    this.caAutoNextParam = null;
    this.caSyncRefParam = null;

    this.caProgBtns = [];
    this.caProgChords = [];
    this.caProgFormulas = [];
    this.caProgRoles = [];
    this.caProgTiers = [];
    this.caProgValues = [];

    this.caProxBtns = [];
    this.caProxTxts = [];
    this.caProxTiers = [];
    this.caProxValues = [];

    this.caCofMajBtns = [];
    this.caCofMajTxts = [];
    this.caCofMajValues = [];

    this.caCofMinBtns = [];
    this.caCofMinTxts = [];
    this.caCofMinValues = [];

    this.caCofDiaBtns = [];
    this.caCofDiaTxts = [];
    this.caCofDiaDegs = [];
    this.caCofDiaValues = [];

    this.caColChordTxtParam = null;
    this.caColMoodTxtParam = null;
    this.caColConsLvlParam = null;
    this.caColConsTxtParam = null;
    this.caColTensLvlParam = null;
    this.caColTensTxtParam = null;
    this.caColTempLvlParam = null;
    this.caColTempTxtParam = null;
    this.caColScaleTxts = [];
    this.caApplyScaleBtns = [];

    this.caColCardBtns = [];
    this.caColCardChords = [];
    this.caColCardTiers = [];
    this.caColCardValues = [];
}

ScaleAssistantService.prototype = new CCL.JS.Component();

ScaleAssistantService.prototype.syncParamsFromState = function (state) {
    if (!this.paramList) return;
    this.isSyncingParams = true;
    try {
        if (this.followScaleParam) this.followScaleParam.value = !!state.followScale;
        if (this.rootMarkParam) this.rootMarkParam.value = !!state.rootMark;
        if (this.outOfScaleAlertParam) this.outOfScaleAlertParam.value = !!state.outOfScaleAlert;
        if (this.scaleDegreesEnabledParam) this.scaleDegreesEnabledParam.value = (state.scaleDegreeMode > 0);
        if (this.scaleDegreeStyleParam) {
            this.scaleDegreeStyleParam.value = (state.scaleDegreeMode > 0) ? state.scaleDegreeMode : clampInt(state.lastDegreeStyle, 1, 2, 1);
        }
        if (this.scaleSourceParam) this.scaleSourceParam.value = clampInt(state.scaleSource, 0, 2, 0);
        if (this.isCustomScaleModeParam) this.isCustomScaleModeParam.value = (state.scaleSource === 1);
        if (this.customRootParam) this.customRootParam.value = clampInt(state.customRoot, 0, 11, 0);
        if (this.customScaleParam) this.customScaleParam.value = clampInt(state.customScaleIndex, 0, kScalePresets.length - 1, 0);
        if (this.pianoRollThemeParam) this.pianoRollThemeParam.value = clampInt(state.pianoRollTheme, 0, 3, 0);
        if (this.lockPlayheadBarOnTempoParam) this.lockPlayheadBarOnTempoParam.value = !!state.lockPlayheadBarOnTempo;
        if (this.autoPinModeParam) this.autoPinModeParam.value = clampInt(state.autoPinMode, 0, 2, 0);
    } finally {
        this.isSyncingParams = false;
    }
};

ScaleAssistantService.prototype.setOriginChord = function (parsed) {
    if (!parsed) return;
    if (this.caActiveChord && (this.caActiveChord.mask !== parsed.mask || this.caActiveChord.root !== parsed.root)) {
        this.caPrevChord = this.caActiveChord;
    }
    this.caRefChord = parsed;
    this.caActiveChord = parsed;
    this.caRefRoot = parsed.root;
    this.caRefMinor = parsed.isMinor;
    var majCenterPc = parsed.isMinor ? mod12(parsed.root + 3) : parsed.root;
    this.caCofCenter = kPcToCofIndex[majCenterPc];
};

ScaleAssistantService.prototype.syncRefFromHostChord = function () {
    var parsed = readCurrentHostChord();
    if (parsed) {
        this.setOriginChord(parsed);
    }
    this.refreshChordAssistantSlots();
};

ScaleAssistantService.prototype.refreshColorTelemetryOnly = function () {
    if (!this.paramList) return;
    var zh = g_isChineseUI;
    var active = this.caActiveChord || this.caRefChord || parseChordFull("C");
    var colorInfo = analyzeChordColor(active, this.caRefRoot, this.caRefMinor);
    var mood = colorMoodLabel(colorInfo, zh);

    var consLvl = clampInt(Math.round(colorInfo.consonance / 12.5), 0, 8, 4);
    var tensLvl = clampInt(Math.round(colorInfo.tension / 12.5), 0, 8, 2);
    var tempLvl = clampInt(Math.round((colorInfo.temperature + 100) / 25.0), 0, 8, 4);
    var tempSign = (colorInfo.temperature >= 0 ? "+" : "") + colorInfo.temperature;

    var scales = inferBestScales(active, this.caPrevChord, zh);
    this.caInferredScales = scales;

    this.isSyncingParams = true;
    try {
        if (this.caColChordTxtParam) this.caColChordTxtParam.value = active.clean;
        if (this.caColMoodTxtParam) this.caColMoodTxtParam.value = mood;
        if (this.caColConsLvlParam) this.caColConsLvlParam.value = consLvl;
        if (this.caColConsTxtParam) this.caColConsTxtParam.value = String(colorInfo.consonance);
        if (this.caColTensLvlParam) this.caColTensLvlParam.value = tensLvl;
        if (this.caColTensTxtParam) this.caColTensTxtParam.value = String(colorInfo.tension);
        if (this.caColTempLvlParam) this.caColTempLvlParam.value = tempLvl;
        if (this.caColTempTxtParam) this.caColTempTxtParam.value = tempSign;
        for (var si = 0; si < kInferredScaleCount; si++) {
            if (this.caColScaleTxts[si]) {
                this.caColScaleTxts[si].value = scales[si] ? scales[si].label : "";
            }
        }
    } finally {
        this.isSyncingParams = false;
    }
};

ScaleAssistantService.prototype.refreshChordAssistantSlots = function () {
    if (!this.paramList) return;
    var zh = g_isChineseUI;
    var algo = this.caAlgoParam ? clampInt(this.caAlgoParam.value, 0, 3, 0) : 0;
    var cadence = this.caCadenceTypeParam ? clampInt(this.caCadenceTypeParam.value, 0, 4, 0) : 0;
    var colorMode = this.caColorModeParam ? clampInt(this.caColorModeParam.value, 0, 3, 0) : 0;
    var complexity = this.caComplexityParam ? clampInt(this.caComplexityParam.value, 0, 1, 0) : 0;
    var proxMode = this.caProxModeParam ? clampInt(this.caProxModeParam.value, 0, 1, 0) : 0;
    var cofVoice = this.caCofVoiceParam ? clampInt(this.caCofVoiceParam.value, 0, 3, 0) : 0;

    var flat = preferFlatsForKey(this.caRefRoot, this.caRefMinor);
    var keyStr = noteName(this.caRefRoot, flat) + (this.caRefMinor ? (zh ? " 小调" : " min") : (zh ? " 大调" : " Maj"));

    var prog = [];
    if (algo === 0) {
        prog = buildCubaseCadenceSlots(this.caRefRoot, this.caRefMinor, cadence, complexity, zh);
    } else if (algo === 1) {
        prog = buildCommonNotesSlots(this.caRefChord, complexity, zh);
    } else if (algo === 2) {
        prog = buildPopJazzSlots(this.caRefRoot, this.caRefMinor, complexity, zh);
    } else {
        prog = buildColorTrajectorySlots(this.caRefChord, this.caRefRoot, this.caRefMinor, colorMode, complexity, zh, kProgSlotCount);
    }

    var prox = buildProximityArcSlots(this.caRefChord, this.caRefRoot, this.caRefMinor, complexity, proxMode);
    var cof = buildFullCofWheel(this.caCofCenter, cofVoice, this.caRefMinor, zh);
    var colorCards = buildColorTrajectorySlots(this.caActiveChord || this.caRefChord, this.caRefRoot, this.caRefMinor, colorMode, complexity, zh, kColorCardCount);

    var subBarMode = (algo === 0) ? 1 : ((algo === 3) ? 2 : 0);

    this.isSyncingParams = true;
    try {
        if (this.caRefMinorParam) this.caRefMinorParam.value = this.caRefMinor ? 1 : 0;
        if (this.caRefLabelParam) this.caRefLabelParam.value = keyStr;
        if (this.caListSubBarModeParam) this.caListSubBarModeParam.value = subBarMode;
        if (this.caCofHubTxtParam) this.caCofHubTxtParam.value = cof.hub;
        if (this.caCofTitleTxtParam) this.caCofTitleTxtParam.value = cof.title;

        for (var i = 0; i < kProgSlotCount; i++) {
            var item = prog[i] || { chord: "", formula: "", role: "", tier: 2 };
            this.caProgValues[i] = item.chord;
            if (this.caProgChords[i]) this.caProgChords[i].value = item.chord;
            if (this.caProgFormulas[i]) this.caProgFormulas[i].value = item.formula;
            if (this.caProgRoles[i]) this.caProgRoles[i].value = item.role;
            if (this.caProgTiers[i]) this.caProgTiers[i].value = clampInt(item.tier, 0, 5, 2);
        }
        for (var j = 0; j < kProxSlotCount; j++) {
            var pObj = prox[j] || { chord: "", tier: 2 };
            this.caProxValues[j] = pObj.chord;
            if (this.caProxTxts[j]) this.caProxTxts[j].value = pObj.chord;
            if (this.caProxTiers[j]) this.caProxTiers[j].value = clampInt(pObj.tier, 0, 5, 2);
        }
        for (var c = 0; c < kCofWheelCount; c++) {
            this.caCofMajValues[c] = cof.maj[c] || "";
            this.caCofMinValues[c] = cof.min[c] || "";
            if (this.caCofMajTxts[c]) this.caCofMajTxts[c].value = this.caCofMajValues[c];
            if (this.caCofMinTxts[c]) this.caCofMinTxts[c].value = this.caCofMinValues[c];
        }
        for (var d = 0; d < kCofDiaCount; d++) {
            this.caCofDiaValues[d] = cof.dia[d] || "";
            if (this.caCofDiaTxts[d]) this.caCofDiaTxts[d].value = this.caCofDiaValues[d];
            if (this.caCofDiaDegs[d]) this.caCofDiaDegs[d].value = cof.diaDegs[d] || "";
        }
        for (var k = 0; k < kColorCardCount; k++) {
            var cc = colorCards[k] || { chord: "", tier: 2 };
            this.caColCardValues[k] = cc.chord;
            if (this.caColCardChords[k]) this.caColCardChords[k].value = cc.chord;
            if (this.caColCardTiers[k]) this.caColCardTiers[k].value = clampInt(cc.tier, 0, 5, 2);
        }
    } finally {
        this.isSyncingParams = false;
    }

    this.refreshColorTelemetryOnly();
};

ScaleAssistantService.prototype.applySuggestedChord = function (chordText, chainNextRef) {
    if (!chordText) return;
    var ok = applyChordToHostTrack(chordText);
    var parsed = parseChordFull(chordText);
    if (parsed) {
        if (this.caActiveChord && (this.caActiveChord.mask !== parsed.mask || this.caActiveChord.root !== parsed.root)) {
            this.caPrevChord = this.caActiveChord;
        }
        this.caActiveChord = parsed;
    }
    if (ok && this.caAutoNextParam && this.caAutoNextParam.value) {
        try {
            if (Host && Host.GUI && Host.GUI.Commands && Host.GUI.Commands.interpretCommand) {
                Host.GUI.Commands.interpretCommand("Navigation", "Right");
            }
        } catch (e) {
        }
        if (chainNextRef && parsed) {
            this.caRefChord = parsed;
            this.caRefRoot = parsed.root;
            this.caRefMinor = parsed.isMinor;
            var majCenterPc = parsed.isMinor ? mod12(parsed.root + 3) : parsed.root;
            this.caCofCenter = kPcToCofIndex[majCenterPc];
            this.refreshChordAssistantSlots();
            return;
        }
    }
    this.refreshColorTelemetryOnly();
};

ScaleAssistantService.prototype.applyInferredScaleAt = function (idx) {
    if (!this.caInferredScales || this.caInferredScales.length === 0) return;
    var target = this.caInferredScales[clampInt(idx, 0, this.caInferredScales.length - 1, 0)];
    if (!target) return;
    var state = readState().state;
    state.scaleSource = 1; // 锁定参考音阶
    state.customRoot = clampInt(target.root, 0, 11, 0);
    state.customScaleIndex = clampInt(target.scaleIndex, 0, kScalePresets.length - 1, 0);
    state.followScale = true;
    writeState(state);
    this.syncParamsFromState(state);
    logConsole((g_isChineseUI ? "已将推算调式同步至音阶助理：" : "Synced inferred scale to Scale Assistant: ") + target.label);
};

ScaleAssistantService.prototype.initialize = function (context) {
    CCL.JS.Component.prototype.initialize.call(this, context);

    g_isChineseUI = detectChineseUI();

    var loaded = readState();
    var state = loaded.state;
    if (loaded.needsMigration) {
        writeState(state);
    }

    this.isSyncingParams = true;
    try {
        this.langZhParam = this.paramList.addParam("langZh");
        this.langZhParam.default = g_isChineseUI;
        this.langZhParam.value = g_isChineseUI;

        this.followScaleParam = this.paramList.addParam("followScale");
        this.followScaleParam.default = false;
        this.followScaleParam.value = !!state.followScale;

        this.rootMarkParam = this.paramList.addParam("rootMark");
        this.rootMarkParam.default = false;
        this.rootMarkParam.value = !!state.rootMark;

        this.outOfScaleAlertParam = this.paramList.addParam("outOfScaleAlert");
        this.outOfScaleAlertParam.default = false;
        this.outOfScaleAlertParam.value = !!state.outOfScaleAlert;

        this.scaleDegreesEnabledParam = this.paramList.addParam("scaleDegreesEnabled");
        this.scaleDegreesEnabledParam.default = false;
        this.scaleDegreesEnabledParam.value = (state.scaleDegreeMode > 0);

        this.scaleDegreeStyleParam = this.paramList.addInteger(1, 2, "scaleDegreeStyle");
        this.scaleDegreeStyleParam.default = 1;
        this.scaleDegreeStyleParam.value = (state.scaleDegreeMode > 0) ? state.scaleDegreeMode : state.lastDegreeStyle;

        this.scaleSourceParam = this.paramList.addList("scaleSource");
        this.scaleSourceParam.appendString(g_isChineseUI ? "宿主调式" : "Host Scale");
        this.scaleSourceParam.appendString(g_isChineseUI ? "锁定音阶" : "Locked Scale");
        this.scaleSourceParam.appendString(g_isChineseUI ? "跟随和弦轨" : "Chord Track");
        this.scaleSourceParam.value = clampInt(state.scaleSource, 0, 2, 0);

        this.isCustomScaleModeParam = this.paramList.addParam("isCustomScaleMode");
        this.isCustomScaleModeParam.default = false;
        this.isCustomScaleModeParam.value = (state.scaleSource === 1);

        this.customRootParam = this.paramList.addList("customRoot");
        for (var r = 0; r < kRootNames.length; r++) {
            this.customRootParam.appendString(kRootNames[r]);
        }
        this.customRootParam.value = clampInt(state.customRoot, 0, 11, 0);

        this.customScaleParam = this.paramList.addList("customScale");
        for (var s = 0; s < kScalePresets.length; s++) {
            this.customScaleParam.appendString(g_isChineseUI ? kScalePresets[s].zh : kScalePresets[s].en);
        }
        this.customScaleParam.value = clampInt(state.customScaleIndex, 0, kScalePresets.length - 1, 0);

        this.pianoRollThemeParam = this.paramList.addInteger(0, 3, "pianoRollTheme");
        this.pianoRollThemeParam.default = 0;
        this.pianoRollThemeParam.value = clampInt(state.pianoRollTheme, 0, 3, 0);

        this.lockPlayheadBarOnTempoParam = this.paramList.addParam("lockPlayheadBarOnTempo");
        this.lockPlayheadBarOnTempoParam.default = true;
        this.lockPlayheadBarOnTempoParam.value = !!state.lockPlayheadBarOnTempo;

        this.autoPinModeParam = this.paramList.addInteger(0, 2, "autoPinMode");
        this.autoPinModeParam.default = 0;
        this.autoPinModeParam.value = clampInt(state.autoPinMode, 0, 2, 0);

        // 原生和弦选择器与色彩和声拓展参数
        this.caTabParam = this.paramList.addInteger(0, 4, "caTab");
        this.caTabParam.default = 0;
        this.caTabParam.value = 0;

        this.caIsAssistantParam = this.paramList.addParam("caIsAssistant");
        this.caIsAssistantParam.default = false;
        this.caIsAssistantParam.value = false;

        this.caAlgoParam = this.paramList.addInteger(0, 3, "caAlgo");
        this.caAlgoParam.default = 0;
        this.caAlgoParam.value = 0;

        this.caListSubBarModeParam = this.paramList.addInteger(0, 2, "caListSubBarMode");
        this.caListSubBarModeParam.default = 1;
        this.caListSubBarModeParam.value = 1;

        this.caCadenceTypeParam = this.paramList.addInteger(0, 4, "caCadenceType");
        this.caCadenceTypeParam.default = 0;
        this.caCadenceTypeParam.value = 0;

        this.caColorModeParam = this.paramList.addInteger(0, 3, "caColorMode");
        this.caColorModeParam.default = 0;
        this.caColorModeParam.value = 0;

        this.caComplexityParam = this.paramList.addInteger(0, 1, "caComplexity");
        this.caComplexityParam.default = 0;
        this.caComplexityParam.value = 0;

        this.caProxModeParam = this.paramList.addInteger(0, 1, "caProxMode");
        this.caProxModeParam.default = 0;
        this.caProxModeParam.value = 0;

        this.caCofVoiceParam = this.paramList.addInteger(0, 3, "caCofVoice");
        this.caCofVoiceParam.default = 0;
        this.caCofVoiceParam.value = 0;

        this.caCofPrevParam = this.paramList.addParam("caCofPrev");
        this.caCofPrevParam.default = false;
        this.caCofPrevParam.value = false;

        this.caCofNextParam = this.paramList.addParam("caCofNext");
        this.caCofNextParam.default = false;
        this.caCofNextParam.value = false;

        this.caCofHubTxtParam = this.paramList.addString("caCofHubTxt");
        this.caCofHubTxtParam.value = "C / Am";

        this.caCofTitleTxtParam = this.paramList.addString("caCofTitleTxt");
        this.caCofTitleTxtParam.value = "";

        this.caRefMinorParam = this.paramList.addInteger(0, 1, "caRefMinor");
        this.caRefMinorParam.default = 0;
        this.caRefMinorParam.value = 0;

        this.caRefLabelParam = this.paramList.addString("caRefLabel");
        this.caRefLabelParam.value = g_isChineseUI ? "C 大调" : "C Maj";

        this.caAutoNextParam = this.paramList.addParam("caAutoNext");
        this.caAutoNextParam.default = false;
        this.caAutoNextParam.value = false;

        this.caSyncRefParam = this.paramList.addParam("caSyncRef");
        this.caSyncRefParam.default = false;
        this.caSyncRefParam.value = false;

        this.caProgBtns = [];
        this.caProgChords = [];
        this.caProgFormulas = [];
        this.caProgRoles = [];
        this.caProgTiers = [];
        this.caProgValues = [];
        for (var pi = 0; pi < kProgSlotCount; pi++) {
            var pb = this.paramList.addParam("caProgBtn" + pi);
            pb.default = false;
            pb.value = false;
            this.caProgBtns.push(pb);
            this.caProgChords.push(this.paramList.addString("caProgChord" + pi));
            this.caProgFormulas.push(this.paramList.addString("caProgFormula" + pi));
            this.caProgRoles.push(this.paramList.addString("caProgRole" + pi));
            var pt = this.paramList.addInteger(0, 5, "caProgTier" + pi);
            pt.default = 0;
            pt.value = 0;
            this.caProgTiers.push(pt);
            this.caProgValues.push("");
        }

        this.caProxBtns = [];
        this.caProxTxts = [];
        this.caProxTiers = [];
        this.caProxValues = [];
        for (var xi = 0; xi < kProxSlotCount; xi++) {
            var xb = this.paramList.addParam("caProxBtn" + xi);
            xb.default = false;
            xb.value = false;
            this.caProxBtns.push(xb);
            this.caProxTxts.push(this.paramList.addString("caProxTxt" + xi));
            var xt = this.paramList.addInteger(0, 5, "caProxTier" + xi);
            xt.default = 0;
            xt.value = 0;
            this.caProxTiers.push(xt);
            this.caProxValues.push("");
        }

        this.caCofMajBtns = [];
        this.caCofMajTxts = [];
        this.caCofMajValues = [];
        this.caCofMinBtns = [];
        this.caCofMinTxts = [];
        this.caCofMinValues = [];
        for (var ci = 0; ci < kCofWheelCount; ci++) {
            var mb = this.paramList.addParam("caCofMajBtn" + ci);
            mb.default = false;
            mb.value = false;
            this.caCofMajBtns.push(mb);
            this.caCofMajTxts.push(this.paramList.addString("caCofMajTxt" + ci));
            this.caCofMajValues.push("");

            var nb = this.paramList.addParam("caCofMinBtn" + ci);
            nb.default = false;
            nb.value = false;
            this.caCofMinBtns.push(nb);
            this.caCofMinTxts.push(this.paramList.addString("caCofMinTxt" + ci));
            this.caCofMinValues.push("");
        }

        this.caCofDiaBtns = [];
        this.caCofDiaTxts = [];
        this.caCofDiaDegs = [];
        this.caCofDiaValues = [];
        for (var di = 0; di < kCofDiaCount; di++) {
            var db = this.paramList.addParam("caCofDiaBtn" + di);
            db.default = false;
            db.value = false;
            this.caCofDiaBtns.push(db);
            this.caCofDiaTxts.push(this.paramList.addString("caCofDiaTxt" + di));
            this.caCofDiaDegs.push(this.paramList.addString("caCofDiaDeg" + di));
            this.caCofDiaValues.push("");
        }

        // Tab 4：色彩和声工作台参数（极简色条 + 3 个可点调式按钮 + 4×3 极简和弦垫）
        this.caColChordTxtParam = this.paramList.addString("caColChordTxt");
        this.caColMoodTxtParam = this.paramList.addString("caColMoodTxt");
        this.caColConsLvlParam = this.paramList.addInteger(0, 8, "caColConsLvl");
        this.caColConsTxtParam = this.paramList.addString("caColConsTxt");
        this.caColTensLvlParam = this.paramList.addInteger(0, 8, "caColTensLvl");
        this.caColTensTxtParam = this.paramList.addString("caColTensTxt");
        this.caColTempLvlParam = this.paramList.addInteger(0, 8, "caColTempLvl");
        this.caColTempTxtParam = this.paramList.addString("caColTempTxt");

        this.caColScaleTxts = [];
        this.caApplyScaleBtns = [];
        for (var si = 0; si < kInferredScaleCount; si++) {
            this.caColScaleTxts.push(this.paramList.addString("caColScaleTxt" + si));
            var sb = this.paramList.addParam("caApplyScale" + si);
            sb.default = false;
            sb.value = false;
            this.caApplyScaleBtns.push(sb);
        }

        this.caColCardBtns = [];
        this.caColCardChords = [];
        this.caColCardTiers = [];
        this.caColCardValues = [];
        for (var ki = 0; ki < kColorCardCount; ki++) {
            var kb = this.paramList.addParam("caColCardBtn" + ki);
            kb.default = false;
            kb.value = false;
            this.caColCardBtns.push(kb);
            this.caColCardChords.push(this.paramList.addString("caColCardChord" + ki));
            var kt = this.paramList.addInteger(0, 5, "caColCardTier" + ki);
            kt.default = 2;
            kt.value = 2;
            this.caColCardTiers.push(kt);
            this.caColCardValues.push("");
        }
    } finally {
        this.isSyncingParams = false;
    }

    this.refreshChordAssistantSlots();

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
    this.langZhParam = null;
    this.followScaleParam = null;
    this.rootMarkParam = null;
    this.outOfScaleAlertParam = null;
    this.scaleDegreesEnabledParam = null;
    this.scaleDegreeStyleParam = null;
    this.scaleSourceParam = null;
    this.isCustomScaleModeParam = null;
    this.customRootParam = null;
    this.customScaleParam = null;
    this.pianoRollThemeParam = null;
    this.lockPlayheadBarOnTempoParam = null;
    this.autoPinModeParam = null;
    this.caTabParam = null;
    this.caIsAssistantParam = null;
    this.caAlgoParam = null;
    this.caListSubBarModeParam = null;
    this.caCadenceTypeParam = null;
    this.caColorModeParam = null;
    this.caComplexityParam = null;
    this.caProxModeParam = null;
    this.caCofVoiceParam = null;
    this.caCofPrevParam = null;
    this.caCofNextParam = null;
    this.caCofHubTxtParam = null;
    this.caCofTitleTxtParam = null;
    this.caRefMinorParam = null;
    this.caRefLabelParam = null;
    this.caAutoNextParam = null;
    this.caSyncRefParam = null;
    this.caProgBtns = [];
    this.caProgChords = [];
    this.caProgFormulas = [];
    this.caProgRoles = [];
    this.caProgTiers = [];
    this.caProgValues = [];
    this.caProxBtns = [];
    this.caProxTxts = [];
    this.caProxTiers = [];
    this.caProxValues = [];
    this.caCofMajBtns = [];
    this.caCofMajTxts = [];
    this.caCofMajValues = [];
    this.caCofMinBtns = [];
    this.caCofMinTxts = [];
    this.caCofMinValues = [];
    this.caCofDiaBtns = [];
    this.caCofDiaTxts = [];
    this.caCofDiaDegs = [];
    this.caCofDiaValues = [];
    this.caColChordTxtParam = null;
    this.caColMoodTxtParam = null;
    this.caColConsLvlParam = null;
    this.caColConsTxtParam = null;
    this.caColTensLvlParam = null;
    this.caColTensTxtParam = null;
    this.caColTempLvlParam = null;
    this.caColTempTxtParam = null;
    this.caColScaleTxts = [];
    this.caApplyScaleBtns = [];
    this.caColCardBtns = [];
    this.caColCardChords = [];
    this.caColCardTiers = [];
    this.caColCardValues = [];
    return CCL.JS.Component.prototype.terminate.call(this);
};

ScaleAssistantService.prototype.paramChanged = function (param) {
    if (this.isSyncingParams || !param) {
        return;
    }

    var name = param.name;

    if (name === "caTab") {
        var tab = clampInt(param.value, 0, 4, 0);
        this.isSyncingParams = true;
        try {
            if (this.caIsAssistantParam) this.caIsAssistantParam.value = (tab > 0);
        } finally {
            this.isSyncingParams = false;
        }
        if (tab > 0) {
            this.syncRefFromHostChord();
        }
        return;
    }
    if (name === "caAlgo" || name === "caCadenceType" || name === "caColorMode" ||
        name === "caComplexity" || name === "caProxMode" || name === "caCofVoice") {
        this.refreshChordAssistantSlots();
        return;
    }
    if (name === "caRefMinor") {
        this.caRefMinor = (clampInt(param.value, 0, 1, 0) === 1);
        var majPc = this.caRefMinor ? mod12(this.caRefRoot + 3) : this.caRefRoot;
        this.caCofCenter = kPcToCofIndex[majPc];
        var nextOrigin = parseChordFull(noteName(this.caRefRoot, preferFlatsForKey(this.caRefRoot, this.caRefMinor)) + (this.caRefMinor ? "m" : ""));
        if (nextOrigin) {
            this.caRefChord = nextOrigin;
            this.caActiveChord = nextOrigin;
        }
        this.refreshChordAssistantSlots();
        return;
    }
    if (name === "caAutoNext") {
        return;
    }
    if (name === "caSyncRef") {
        if (param.value) {
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            this.syncRefFromHostChord();
        }
        return;
    }
    if (name.indexOf("caApplyScale") === 0) {
        if (param.value) {
            var sIdx = clampInt(name.slice(12), 0, kInferredScaleCount - 1, 0);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            this.applyInferredScaleAt(sIdx);
        }
        return;
    }
    if (name === "caCofPrev" || name === "caCofNext") {
        if (param.value) {
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            this.caCofCenter = mod12(this.caCofCenter + (name === "caCofNext" ? 1 : -1));
            var centerMajPc = kCofOrder[this.caCofCenter];
            this.caRefRoot = this.caRefMinor ? mod12(centerMajPc + 9) : centerMajPc;
            var rotChord = parseChordFull(this.caRefMinor ? kCofMinNames[this.caCofCenter] : kCofMajNames[this.caCofCenter]);
            if (rotChord) {
                this.caRefChord = rotChord;
                this.caActiveChord = rotChord;
            }
            this.refreshChordAssistantSlots();
        }
        return;
    }
    if (name.indexOf("caProgBtn") === 0) {
        if (param.value) {
            var pIdx = clampInt(name.slice(9), 0, kProgSlotCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (pIdx >= 0 && this.caProgValues[pIdx]) {
                this.applySuggestedChord(this.caProgValues[pIdx], true);
            }
        }
        return;
    }
    if (name.indexOf("caProxBtn") === 0) {
        if (param.value) {
            var xIdx = clampInt(name.slice(9), 0, kProxSlotCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (xIdx >= 0 && this.caProxValues[xIdx]) {
                this.applySuggestedChord(this.caProxValues[xIdx], false);
            }
        }
        return;
    }
    if (name.indexOf("caCofMajBtn") === 0) {
        if (param.value) {
            var mIdx = clampInt(name.slice(11), 0, kCofWheelCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (mIdx >= 0 && this.caCofMajValues[mIdx]) {
                this.applySuggestedChord(this.caCofMajValues[mIdx], false);
            }
        }
        return;
    }
    if (name.indexOf("caCofMinBtn") === 0) {
        if (param.value) {
            var nIdx = clampInt(name.slice(11), 0, kCofWheelCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (nIdx >= 0 && this.caCofMinValues[nIdx]) {
                this.applySuggestedChord(this.caCofMinValues[nIdx], false);
            }
        }
        return;
    }
    if (name.indexOf("caCofDiaBtn") === 0) {
        if (param.value) {
            var dIdx = clampInt(name.slice(11), 0, kCofDiaCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (dIdx >= 0 && this.caCofDiaValues[dIdx]) {
                this.applySuggestedChord(this.caCofDiaValues[dIdx], false);
            }
        }
        return;
    }
    if (name.indexOf("caColCardBtn") === 0) {
        if (param.value) {
            var kIdx = clampInt(name.slice(12), 0, kColorCardCount - 1, -1);
            this.isSyncingParams = true;
            try { param.value = false; } finally { this.isSyncingParams = false; }
            if (kIdx >= 0 && this.caColCardValues[kIdx]) {
                this.applySuggestedChord(this.caColCardValues[kIdx], true);
                this.refreshChordAssistantSlots();
            }
        }
        return;
    }

    // --- 持久化音阶助理与走带/插件设置 ---
    var state = readState().state;
    if (name === "followScale") {
        state.followScale = !!param.value;
    } else if (name === "rootMark") {
        state.rootMark = !!param.value;
    } else if (name === "outOfScaleAlert") {
        state.outOfScaleAlert = !!param.value;
    } else if (name === "scaleDegreesEnabled") {
        state.scaleDegreeMode = param.value ? clampInt(state.lastDegreeStyle, 1, 2, 1) : 0;
    } else if (name === "scaleDegreeStyle") {
        var styleVal = clampInt(param.value, 1, 2, 1);
        state.lastDegreeStyle = styleVal;
        if (state.scaleDegreeMode > 0) {
            state.scaleDegreeMode = styleVal;
        }
    } else if (name === "scaleSource") {
        state.scaleSource = clampInt(param.value, 0, 2, 0);
        this.isSyncingParams = true;
        try {
            if (this.isCustomScaleModeParam) {
                this.isCustomScaleModeParam.value = (state.scaleSource === 1);
            }
        } finally {
            this.isSyncingParams = false;
        }
    } else if (name === "customRoot") {
        state.customRoot = clampInt(param.value, 0, 11, 0);
    } else if (name === "customScale") {
        state.customScaleIndex = clampInt(param.value, 0, kScalePresets.length - 1, 0);
    } else if (name === "pianoRollTheme") {
        state.pianoRollTheme = clampInt(param.value, 0, 3, 0);
        if (state.pianoRollTheme >= 1 && state.pianoRollTheme <= 3) {
            state.lastLightTheme = state.pianoRollTheme;
        }
    } else if (name === "lockPlayheadBarOnTempo") {
        state.lockPlayheadBarOnTempo = !!param.value;
    } else if (name === "autoPinMode") {
        state.autoPinMode = clampInt(param.value, 0, 2, 0);
    } else {
        return;
    }
    writeState(state);
    logConsole("State: follow=" + (state.followScale ? "ON" : "OFF") +
        " root=" + (state.rootMark ? "ON" : "OFF") +
        " alert=" + (state.outOfScaleAlert ? "ON" : "OFF") +
        " deg=" + state.scaleDegreeMode +
        " src=" + scaleSourceLabel(state.scaleSource) +
        " theme=" + themeLabel(state.pianoRollTheme));
};

function createScaleAssistantService() {
    return new ScaleAssistantService();
}

function toggleBooleanField(fieldName, zhLabel, enLabel) {
    ensureOverlayThemeLoaded();
    var state = readState().state;
    state[fieldName] = !state[fieldName];
    writeState(state);

    var svc = getLiveService();
    if (svc && svc.syncParamsFromState) {
        svc.syncParamsFromState(state);
    }

    var label = g_isChineseUI ? zhLabel : enLabel;
    logConsole(label + ": " + (state[fieldName] ? "ON" : "OFF"));
}

function createToggleScaleGuideTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            toggleBooleanField("followScale", "跟随调式", "Scale Guide");
            return Host.Results.kResultOk;
        }
    };
}

function createToggleRootMarkTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            toggleBooleanField("rootMark", "主音标记", "Root Marker");
            return Host.Results.kResultOk;
        }
    };
}

function createToggleOutOfScaleAlertTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            toggleBooleanField("outOfScaleAlert", "调外音提示", "Out-of-Scale Alert");
            return Host.Results.kResultOk;
        }
    };
}

function createToggleScaleDegreesTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            ensureOverlayThemeLoaded();
            var state = readState().state;
            if (state.scaleDegreeMode > 0) {
                state.lastDegreeStyle = state.scaleDegreeMode;
                state.scaleDegreeMode = 0;
            } else {
                state.scaleDegreeMode = clampInt(state.lastDegreeStyle, 1, 2, 1);
            }
            writeState(state);
            var svc = getLiveService();
            if (svc && svc.syncParamsFromState) {
                svc.syncParamsFromState(state);
            }
            logConsole((g_isChineseUI ? "琴键音级: " : "Key Scale Degrees: ") + (state.scaleDegreeMode > 0 ? "ON" : "OFF"));
            return Host.Results.kResultOk;
        }
    };
}

function createCycleScaleSourceTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            ensureOverlayThemeLoaded();
            var state = readState().state;
            state.scaleSource = (state.scaleSource + 1) % 3;
            writeState(state);
            var svc = getLiveService();
            if (svc && svc.syncParamsFromState) {
                svc.syncParamsFromState(state);
            }
            logConsole((g_isChineseUI ? "参考音阶来源: " : "Scale Source: ") + scaleSourceLabel(state.scaleSource));
            return Host.Results.kResultOk;
        }
    };
}

function createToggleLightRollTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            ensureOverlayThemeLoaded();
            var state = readState().state;
            if (state.pianoRollTheme > 0) {
                state.lastLightTheme = state.pianoRollTheme;
                state.pianoRollTheme = 0;
            } else {
                state.pianoRollTheme = clampInt(state.lastLightTheme, 1, 3, 1);
            }
            writeState(state);

            var svc = getLiveService();
            if (svc && svc.syncParamsFromState) {
                svc.syncParamsFromState(state);
            }

            logConsole((g_isChineseUI ? "钢琴卷帘主题: " : "Piano Roll Theme: ") + themeLabel(state.pianoRollTheme));
            return Host.Results.kResultOk;
        }
    };
}

function createToggleTempoBarLockTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            toggleBooleanField("lockPlayheadBarOnTempo", "变速锚定播放线小节", "Lock Playhead Bar on Tempo Change");
            return Host.Results.kResultOk;
        }
    };
}

function createRefreshScaleGuideTask() {
    return {
        interfaces: [Host.Interfaces.IEditTask],
        prepareEdit: function () { return Host.Results.kResultOk; },
        performEdit: function () {
            ensureOverlayThemeLoaded();
            var state = readState().state;
            writeState(state);
            var svc = getLiveService();
            if (svc && svc.syncParamsFromState) {
                svc.syncParamsFromState(state);
            }
            logConsole(g_isChineseUI ? "已刷新音阶引导视图。" : "Refreshed Scale Guide view.");
            return Host.Results.kResultOk;
        }
    };
}
