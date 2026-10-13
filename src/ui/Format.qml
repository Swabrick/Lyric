pragma Singleton
import QtQuick

// Small display-formatting helpers shared by the screens.
QtObject {
    // 83.4 -> "1:23", 3725 -> "1:02:05". Negative or unknown lengths show "0:00".
    function time(seconds) {
        var total = Math.max(0, Math.round(seconds || 0))
        var h = Math.floor(total / 3600)
        var m = Math.floor((total % 3600) / 60)
        var s = total % 60
        var ss = (s < 10 ? "0" : "") + s
        if (h > 0)
            return h + ":" + (m < 10 ? "0" : "") + m + ":" + ss
        return m + ":" + ss
    }
}
