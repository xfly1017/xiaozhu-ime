package co.heyin.xiaozhu.ime

import android.content.Context
import java.io.Closeable
import java.io.File
import java.security.MessageDigest

/** One decoder owns text, reading and key consumption. Legacy learning stays untouched. */
class MatureInputCore private constructor(private var handle: Long, private val user: String) : Closeable {
    data class Result(val preedit: String, val candidates: List<PinyinDictionary.Candidate>, val segments: List<Pair<String,String>>)
    companion object {
        init { System.loadLibrary("focus_mature_android") }
        private fun userPath(context: Context) = File(context.filesDir,"mature-v1/local").absolutePath
        fun exportLearning(context: Context): String = nativeExport(userPath(context))
        fun mergeLearning(context: Context, document: String) = nativeMerge(userPath(context), document)
        fun forgetLearning(context: Context, word: String, reading: String) = nativeForget(userPath(context),word,reading)
        @JvmStatic private external fun nativeExport(user: String): String
        @JvmStatic private external fun nativeMerge(user: String, document: String)
        @JvmStatic private external fun nativeForget(user: String, word: String, reading: String)
        fun load(context: Context): MatureInputCore {
            val root=File(context.filesDir,"mature-v1/assets").apply { mkdirs() }
            val manifest=context.assets.open("ime/mature/assets.sha256").bufferedReader(Charsets.UTF_8).use { it.readLines() }
            for(line in manifest) {
                val (hash,name)=line.split(' ',limit=2)
                val target=File(root,name)
                fun digest(file:File)=MessageDigest.getInstance("SHA-256").digest(file.readBytes()).joinToString("") { "%02x".format(it) }
                if(!target.exists()||digest(target)!=hash){
                    val temporary=File(root,"$name.tmp")
                    context.assets.open("ime/mature/$name").use { input -> temporary.outputStream().use { input.copyTo(it) } }
                    check(digest(temporary)==hash) { "Mature asset checksum mismatch" }
                    check(temporary.renameTo(target)) { "Mature asset installation failed" }
                }
            }
            val user=File(context.filesDir,"mature-v1/local").absolutePath
            val handle=nativeCreate(File(root,"sc.dict").absolutePath,File(root,"zh_CN.lm").absolutePath,user)
            check(handle!=0L) { "Mature core initialization failed" }
            return MatureInputCore(handle,user)
        }
        @JvmStatic private external fun nativeCreate(dict:String,model:String,user:String):Long
        @JvmStatic private external fun nativeQuery(handle:Long,raw:String,context:String,limit:Int):Array<String>
        @JvmStatic private external fun nativeLearn(handle:Long,text:String,spelling:String,user:String)
        @JvmStatic private external fun nativeDestroy(handle:Long)
    }
    @Synchronized fun query(raw:String,context:String="",limit:Int=Int.MAX_VALUE):Result {
        check(handle!=0L)
        val values=nativeQuery(handle,raw,context,limit)
        val options=values[1].lineSequence().mapNotNull { line ->
            val fields=line.split('\t')
            if(fields.size!=4) null else {
                val start=fields[1].toInt(); val end=fields[2].toInt(); val syllable=fields[3]
                val prefix=raw.take(start).trimEnd('\'')
                val tail=raw.drop(end).trimStart('\'')
                syllable to listOf(prefix,syllable,tail).filter { it.isNotEmpty() }.joinToString("'")
            }
        }.toList()
        val candidates=values.drop(2).chunked(4).map { fields ->
            PinyinDictionary.Candidate(fields[0],raw.drop(fields[2].toInt()).trimStart('\''),reading=fields[1],mature=true)
        }
        return Result(values[0],candidates,options)
    }
    @Synchronized fun learn(text:String,spelling:String) {check(handle!=0L);nativeLearn(handle,text,spelling,user)}
    @Synchronized override fun close(){if(handle!=0L){nativeDestroy(handle);handle=0}}
}
