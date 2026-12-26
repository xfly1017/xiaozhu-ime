package co.heyin.xiaozhu.ime

import android.net.Uri

enum class ImeLayout {
    Chinese,
    English,
    Number,
    Symbols,
}

enum class ShiftState {
    Off,
    Once,
    Locked,
}

enum class KeyboardPanel {
    None,
    Favorites,
    Clipboard,
    Knowledge,
    Candidates,
}

sealed class ImeKeyAction {
    data class PreeditCursor(val offset: Int) : ImeKeyAction()
    data class T9Digit(val digit: Char) : ImeKeyAction()
    data class Text(val value: String) : ImeKeyAction()
    data class Switch(val layout: ImeLayout) : ImeKeyAction()
    object Backspace : ImeKeyAction()
    object Clear : ImeKeyAction()
    object Space : ImeKeyAction()
    object VoiceStart : ImeKeyAction()
    object VoiceStop : ImeKeyAction()
    object VoiceCancel : ImeKeyAction()
    object VoiceConfirm : ImeKeyAction()
    object VoiceDismiss : ImeKeyAction()
    object Enter : ImeKeyAction()
    object Shift : ImeKeyAction()
    object Hide : ImeKeyAction()
    object ExpandCandidates : ImeKeyAction()
    object Favorites : ImeKeyAction()
    object HidePanel : ImeKeyAction()
    object ClipboardExpand : ImeKeyAction()
    object ClipboardDismiss : ImeKeyAction()
    object OpenBackup : ImeKeyAction()
    data class Candidate(val index: Int) : ImeKeyAction()
    data class CandidateTouch(val active: Boolean) : ImeKeyAction()
    data class KnowledgeDetails(val name: String) : ImeKeyAction()
    data class KnowledgeText(val text: String) : ImeKeyAction()
    data class Segment(val replacement: String) : ImeKeyAction()
    data class SymbolCategory(val index: Int) : ImeKeyAction()
    data class FavoriteCategory(val id: String) : ImeKeyAction()
    data class FavoriteText(val text: String) : ImeKeyAction()
    data class FavoriteFile(val uri: Uri, val mime: String, val name: String) : ImeKeyAction()
    data class AddClipboardFavorite(val text: String) : ImeKeyAction()
    data class CommitClipboard(val text: String) : ImeKeyAction()
}
