package co.heyin.xiaozhu.ime

import com.doubao.ime.app.KnowledgeIndex
import com.doubao.ime.app.KnowledgeParser
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class KnowledgeIndexTest {
    @Test
    fun importedKnowledgeMatchesLettersAndT9WithoutChangingItsDefinition() {
        val document = KnowledgeParser.parse("一、心所（1种）\n1. 嗔\n对境发怒。")
        val index = KnowledgeIndex(document, mapOf("嗔" to "chen"))
        val letters = index.lookup("chen")
        assertEquals("嗔", letters.single().name)
        assertEquals("对境发怒。", letters.single().definition)
        assertEquals("嗔", index.lookup("2436").single().name)
        assertTrue(index.lookup("24367").isEmpty())
        assertTrue(index.spellings().any { it[0] == "嗔" && it[1] == "chen" })
    }

    @Test
    fun entriesWithoutDefinitionStaySearchableButHaveNoDetails() {
        val document = KnowledgeParser.parse("一、心不相应行法（2种）\n1. 时\n2. 定义项\n有可展示的释义。")
        val index = KnowledgeIndex(document, mapOf("时" to "shi", "定义项" to "dingyixiang"))
        val bare = index.lookup("shi").single()
        assertEquals("时", bare.name)
        assertTrue(!bare.hasDetails())
        assertTrue(index.lookup("dingyixiang").single().hasDetails())
        assertTrue(document.roots.single().hasDetails())
    }
}
