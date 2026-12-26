package co.heyin.xiaozhu.ime

import org.junit.Assert.assertEquals
import org.junit.Test

class KeyboardSpecTest {
    @Test
    fun chineseMatchesYamlPercents() {
        val keys = KeyboardSpec.chinese("搜索")
        val two = keys.first { it.label == "2" }
        assertEquals(40.89f, two.x, 0.01f)
        assertEquals(18.13f, two.w, 0.01f)
        val space = keys.first { it.action == ImeKeyAction.Space }
        assertEquals(34.94f, space.x, 0.01f)
        assertEquals(30.04f, space.w, 0.01f)
        val enter = keys.first { it.action == ImeKeyAction.Enter }
        assertEquals(80.17f, enter.x, 0.01f)
        assertEquals(2f, enter.rows, 0.01f)
        val punct = keys.filter { it.x == 4.00f && it.w == 15.56f && it.row < 3f }
        assertEquals(4, punct.size)
        assertEquals(setOf("，", "。", "？", "！"), punct.map { it.label }.toSet())
    }

    @Test
    fun singlePinyinOptionStartsAtTop() {
        val segment = KeyboardSpec.chinese("搜索", listOf("gen" to "gen")).first { it.label == "gen" }
        assertEquals(0f, segment.row, 0.01f)
        assertEquals(0.75f, segment.rows, 0.01f)
    }

    @Test
    fun numberDoneSpansThreeRows() {
        val done = KeyboardSpec.number().first { it.label == "完成" }
        assertEquals(73.84f, done.x, 0.01f)
        assertEquals(3f, done.rows, 0.01f)
        assertEquals(KeyboardSpec.COLOR_HILITE, done.background)
    }

    @Test
    fun englishShiftAndReturnMatchYaml() {
        val keys = KeyboardSpec.english(ShiftState.Off, "换行")
        val shift = keys.first { it.kind == KeyboardSpec.Kind.Shift }
        assertEquals(3.47f, shift.x, 0.01f)
        assertEquals(11.47f, shift.w, 0.01f)
        val enter = keys.first { it.action == ImeKeyAction.Enter }
        assertEquals(77.97f, enter.x, 0.01f)
        assertEquals(18.31f, enter.w, 0.01f)
    }

    @Test
    fun symbolsKeepGridAndCategoryActions() {
        val common = KeyboardSpec.symbols()
        assertEquals(listOf(10, 10, 8, 10), (0..3).map { row -> common.count { it.row == row.toFloat() } })
        assertEquals(KeyboardSpec.Kind.SymbolNav, common.last().kind)
        assertEquals(ImeKeyAction.Backspace, common.last { it.row == 2f }.action)
        assertEquals(11.3f, common.first { it.label == "123" }.w, 0.01f)
        assertEquals(ImeKeyAction.SymbolCategory(7), common.first { it.label == "◷" }.action)
        assertEquals("★", KeyboardSpec.symbols(7, listOf("★")).first().label)
        assertEquals(ImeKeyAction.SymbolCategory(8), common.first { it.label == "中" }.action)
        assertEquals(ImeKeyAction.SymbolCategory(9), common.first { it.label == "英" }.action)
        assertEquals("【", KeyboardSpec.symbols(8)[4].label)
        assertEquals("$", KeyboardSpec.symbols(9)[16].label)
        assertEquals(ImeKeyAction.SymbolCategory(2), common.first { it.label == "$¥" }.action)
        assertEquals("¥", KeyboardSpec.symbols(2).first().label)
    }
}
