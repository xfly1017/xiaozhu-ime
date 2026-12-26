package co.heyin.xiaozhu.ime

/** Account learning merge is implemented by the same native core as candidate ranking. */
object LearningMerger {
    init { System.loadLibrary("zhu_ime_core") }

    external fun merge(snapshots: Array<String>): String?
}
