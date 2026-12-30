/*
 * YinYeng Ableton blind-listening controller.
 *
 * The public session contract is deliberately small: trials.tsv, anonymous
 * audio/tNN-A.wav + audio/tNN-B.wav, votes.tsv and closed.  The private key
 * and source spec are never read.  Audio messages are sent to the maxpat:
 * outlet 0 = status, outlet 1 = groove~ control, outlet 2 = polybuffer~ append.
 *
 * File I/O uses Max's File object and must be verified in a real Live/M4L
 * device.  In particular, readwrite + position=eof is the append boundary.
 */

autowatch = 1;
inlets = 1;
outlets = 3;

var root = "";
var trials = [];
var votes = {};
var index = 0;
var confidence = 2;
var note = "";
var selected = "";
var closed = false;

function joinPath(base, child) {
    if (base.charAt(base.length - 1) == "/") return base + child;
    return base + "/" + child;
}

function status(message) {
    outlet(0, "status", message);
}

function readLines(path) {
    var file = new File(path, "read");
    var lines = [];
    if (!file.isopen) {
        file.close();
        throw new Error("cannot open " + path);
    }
    while (true) {
        var line = file.readline();
        if (line === null) break;
        if (line !== null && line !== "") {
            lines.push(String(line).replace(/[\r\n]+$/, ""));
        }
    }
    file.close();
    return lines;
}

function readTrials() {
    var lines = readLines(joinPath(root, "trials.tsv"));
    if (lines.length < 2 || lines[0] != "trial\tA\tB") {
        throw new Error("invalid trial header");
    }
    var result = [];
    for (var i = 1; i < lines.length; i++) {
        var parts = lines[i].split("\t");
        if (parts.length != 3 || !/^t[0-9]+$/.test(parts[0]) ||
            parts[1] != "audio/" + parts[0] + "-A.wav" ||
            parts[2] != "audio/" + parts[0] + "-B.wav") {
            throw new Error("invalid anonymous trial row");
        }
        result.push({id: parts[0], A: parts[1], B: parts[2]});
    }
    if (!result.length) throw new Error("empty session");
    return result;
}

function readVotes() {
    var lines = readLines(joinPath(root, "votes.tsv"));
    if (!lines.length || lines[0] != "trial\tchoice\tconfidence\tnote") {
        throw new Error("invalid vote header");
    }
    var result = {};
    for (var i = 1; i < lines.length; i++) {
        var parts = lines[i].split("\t");
        if (parts.length != 4 || !/^t[0-9]+$/.test(parts[0]) || result[parts[0]]) {
            throw new Error("duplicate or malformed vote");
        }
        if (!(parts[1] == "A" || parts[1] == "B" || parts[1] == "tie") ||
            !/^[123]$/.test(parts[2])) {
            throw new Error("invalid vote choice or confidence");
        }
        result[parts[0]] = {
            choice: parts[1],
            confidence: parseInt(parts[2], 10),
            note: parts[3]
        };
    }
    return result;
}

function hasFile(path) {
    var file = new File(path, "read");
    var result = file.isopen;
    file.close();
    return result;
}

function countVotes() {
    var total = 0;
    for (var id in votes) {
        if (votes.hasOwnProperty(id)) total++;
    }
    return total;
}

function currentTrial() {
    return trials[index];
}

function bufferName(trialIndex, side) {
    var offset = side == "A" ? 1 : 2;
    return "yinyeng_ab." + (trialIndex * 2 + offset);
}

function updateIndex() {
    while (index < trials.length - 1 && votes[trials[index].id]) index++;
}

function emitState() {
    var trial = currentTrial();
    if (!trial) return;
    status("trial " + (index + 1) + "/" + trials.length +
        " " + trial.id + (votes[trial.id] ? " [LOCKED]" : "") +
        " confidence=" + confidence + " selected=" + (selected || "-"));
}

function loadSession(path) {
    root = String(path);
    trials = readTrials();
    votes = readVotes();
    index = 0;
    confidence = 2;
    note = "";
    selected = "";
    closed = hasFile(joinPath(root, "closed"));
    updateIndex();

    // polybuffer~ uses append for files and exposes 1-based named buffers.
    // Keep the deterministic A/B order so groove~ can select by name.
    outlet(2, "clear");
    for (var i = 0; i < trials.length; i++) {
        outlet(2, "append", joinPath(root, trials[i].A));
        outlet(2, "append", joinPath(root, trials[i].B));
    }
    status(closed ? "session closed; votes locked" : "session loaded");
    emitState();
}

function stopAudio() {
    // groove~ stops when its playback-speed inlet receives 0.
    outlet(1, 0);
}

function listen(side) {
    if (closed) { status("session closed"); return; }
    var trial = currentTrial();
    if (!trial) return;
    stopAudio();
    outlet(1, "set", bufferName(index, side));
    outlet(1, 1);
    outlet(1, "startloop");
    selected = side;
    status("playing " + trial.id + " " + side);
    emitState();
}

function navigate(delta) {
    stopAudio();
    index = Math.max(0, Math.min(trials.length - 1, index + delta));
    confidence = 2;
    note = "";
    selected = "";
    emitState();
}

function appendVote(choice) {
    if (closed) { status("session closed"); return; }
    var trial = currentTrial();
    if (!trial || votes[trial.id]) { status("vote already locked"); return; }
    stopAudio();
    var safeNote = String(note).replace(/[\t\r\n]/g, " ");
    var file = new File(joinPath(root, "votes.tsv"), "readwrite");
    if (!file.isopen) {
        status("vote file could not be opened");
        file.close();
        return;
    }
    file.position = file.eof;
    file.writeline(trial.id + "\t" + choice + "\t" + confidence + "\t" + safeNote);
    file.close();
    votes[trial.id] = {choice: choice, confidence: confidence, note: safeNote};
    selected = "";
    if (countVotes() == trials.length) {
        var marker = new File(joinPath(root, "closed"), "write");
        if (!marker.isopen) {
            marker.close();
            status("could not write closed marker");
            return;
        }
        marker.writeline("complete");
        marker.close();
        closed = true;
        status("all votes locked; close device before scoring");
    } else {
        index = Math.min(index + 1, trials.length - 1);
        updateIndex();
        status("vote locked");
        emitState();
    }
}

function setConfidence(value) {
    value = parseInt(value, 10);
    if (value >= 1 && value <= 3) confidence = value;
    emitState();
}

function setNote(value) {
    note = String(value).replace(/[\t\r\n]/g, " ");
    emitState();
}

function anything() {
    var args = arrayfromargs(arguments);
    var command = messagename;
    try {
        if (command == "load") loadSession(args.join(" "));
        else if (command == "listen" && args.length) listen(String(args[0]));
        else if (command == "stop") stopAudio();
        else if (command == "next") navigate(1);
        else if (command == "prev") navigate(-1);
        else if (command == "confidence" && args.length) setConfidence(args[0]);
        else if (command == "note") setNote(args.join(" "));
        else if (command == "vote" && args.length) appendVote(String(args[0]));
        else if (command == "state") emitState();
    } catch (error) {
        status("error: " + error.message);
    }
}

function load(path) {
    loadSession(path);
}

function bang() {
    emitState();
}
