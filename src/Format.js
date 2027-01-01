.pragma library

function pad(value) {
    return value < 10 ? "0" + value : "" + value;
}

function time(seconds) {
    if (!isFinite(seconds) || seconds < 0)
        seconds = 0;
    var total = Math.floor(seconds);
    var hours = Math.floor(total / 3600);
    var minutes = Math.floor((total % 3600) / 60);
    var secs = total % 60;
    return hours > 0 ? hours + ":" + pad(minutes) + ":" + pad(secs) : minutes + ":" + pad(secs);
}

function precise(seconds) {
    if (!isFinite(seconds) || seconds < 0)
        seconds = 0;
    // The transport supports 10 ms nudges, so show hundredths rather than
    // hiding those adjustments behind a one-decimal display.
    var totalHundredths = Math.round(seconds * 100);
    var whole = Math.floor(totalHundredths / 100);
    var fraction = totalHundredths % 100;
    return time(whole) + "." + pad(fraction);
}
