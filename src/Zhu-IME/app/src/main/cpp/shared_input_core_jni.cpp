#include <jni.h>

#include <cstdint>
#include <string>
#include <vector>

#include "focus_core_c.h"
#include "focus_core.h"

namespace {
focus_core_handle* Handle(jlong value) {
  return reinterpret_cast<focus_core_handle*>(static_cast<uintptr_t>(value));
}

std::string Bytes(JNIEnv* env, jbyteArray value) {
  if (value == nullptr) return {};
  const jsize size = env->GetArrayLength(value);
  std::string result(static_cast<size_t>(size), '\0');
  if (size > 0) env->GetByteArrayRegion(value, 0, size,
                                       reinterpret_cast<jbyte*>(result.data()));
  return result;
}

std::string Utf8(JNIEnv* env, jstring value) {
  if (value == nullptr) return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (chars == nullptr) return {};
  std::string result(chars);
  env->ReleaseStringUTFChars(value, chars);
  return result;
}

std::string CandidateText(const focus_core_handle* handle, size_t index,
                          int part) {
  auto read = part == 0 ? focus_core_candidate_word :
      part == 1 ? focus_core_candidate_suffix : focus_core_candidate_label;
  const size_t length = read(handle, index, nullptr, 0);
  if (length == 0) return {};
  std::string result(length, '\0');
  read(handle, index, result.data(), result.size());
  result.resize(length - 1);
  return result;
}
}  // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeCreate(
    JNIEnv* env, jobject, jbyteArray primary, jbyteArray supplement,
    jbyteArray shared) {
  auto* handle = focus_core_create();
  if (handle == nullptr) return 0;
  for (jbyteArray input : {primary, supplement, shared}) {
    const auto source = Bytes(env, input);
    if (source.empty() ||
        !focus_core_load(handle, source.data(), source.size())) {
      focus_core_destroy(handle);
      return 0;
    }
  }
  focus_core_prepare(handle);
  return static_cast<jlong>(reinterpret_cast<uintptr_t>(handle));
}

extern "C" JNIEXPORT void JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeDestroy(
    JNIEnv*, jobject, jlong value) {
  focus_core_destroy(Handle(value));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeLoadContextModel(
    JNIEnv* env, jobject, jlong value, jbyteArray data) {
  const auto model = Bytes(env, data);
  return focus_core_load_context_model(Handle(value), model.data(), model.size()) == 1;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeQuery(
    JNIEnv* env, jobject, jlong value, jstring code, jint limit, jstring context,
    jboolean characters, jboolean nine_key) {
  const auto input = Utf8(env, code);
  const auto prefix = Utf8(env, context);
  const size_t count = characters ? focus_core_query_characters(Handle(value), input.c_str(),
      limit > 0 ? static_cast<size_t>(limit) : 0) :
      focus_core_query_mode(Handle(value), input.c_str(),
      limit > 0 ? static_cast<size_t>(limit) : 0, prefix.c_str(), nine_key ? 1 : 0);
  jclass string_class = env->FindClass("java/lang/String");
  if (string_class == nullptr) return nullptr;
  jobjectArray result = env->NewObjectArray(static_cast<jsize>(count * 3),
                                             string_class, nullptr);
  env->DeleteLocalRef(string_class);
  if (result == nullptr) return nullptr;
  for (size_t index = 0; index < count; ++index) {
    for (int part = 0; part < 3; ++part) {
      auto text = CandidateText(Handle(value), index, part);
      jstring item = env->NewStringUTF(text.c_str());
      if (item == nullptr) return result;
      env->SetObjectArrayElement(result, static_cast<jsize>(index * 3 + part), item);
      env->DeleteLocalRef(item);
    }
  }
  return result;
}

extern "C" JNIEXPORT void JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeCorrectionBackspace(
    JNIEnv* env, jobject, jlong value, jstring before, jstring after) {
  const auto a = Utf8(env, before), b = Utf8(env, after);
  focus_core_correction_backspace(Handle(value), a.c_str(), b.c_str());
}
extern "C" JNIEXPORT void JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeCorrectionReset(
    JNIEnv*, jobject, jlong value) {
  focus_core_correction_reset(Handle(value));
}
extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeCorrectionConfirm(
    JNIEnv* env, jobject, jlong value, jstring code, jstring word) {
  const auto a = Utf8(env, code), b = Utf8(env, word);
  return focus_core_correction_confirm(Handle(value), a.c_str(), b.c_str()) == 1;
}
extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeImportCorrections(
    JNIEnv* env, jobject, jlong value, jstring snapshot) {
  const auto data = Utf8(env, snapshot);
  return focus_core_import_corrections(Handle(value), data.data(), data.size()) == 1;
}
extern "C" JNIEXPORT jstring JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeExportCorrections(
    JNIEnv* env, jobject, jlong value) {
  const auto length = focus_core_export_corrections(Handle(value), nullptr, 0);
  if (length == 0) return nullptr;
  std::string data(length, '\0');
  focus_core_export_corrections(Handle(value), data.data(), data.size());
  return env->NewStringUTF(data.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeSetKnowledge(
    JNIEnv* env, jobject, jlong value, jbyteArray entries) {
  const auto source = Bytes(env, entries);
  return focus_core_set_knowledge(Handle(value), source.data(), source.size()) == 1;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeSegments(
    JNIEnv* env, jobject, jlong value, jstring code) {
  const auto input = Utf8(env, code);
  const size_t count = focus_core_query_segments(Handle(value), input.c_str());
  jclass string_class = env->FindClass("java/lang/String");
  if (string_class == nullptr) return nullptr;
  jobjectArray result = env->NewObjectArray(static_cast<jsize>(count * 2),
                                             string_class, nullptr);
  env->DeleteLocalRef(string_class);
  if (result == nullptr) return nullptr;
  for (size_t index = 0; index < count; ++index) {
    for (int part = 0; part < 2; ++part) {
      const auto read = part == 0 ? focus_core_segment_label :
                                    focus_core_segment_replacement;
      const size_t length = read(Handle(value), index, nullptr, 0);
      if (length == 0) return result;
      std::string output(length, '\0');
      read(Handle(value), index, output.data(), output.size());
      jstring item = env->NewStringUTF(output.c_str());
      if (item == nullptr) return result;
      env->SetObjectArrayElement(result, static_cast<jsize>(index * 2 + part), item);
      env->DeleteLocalRef(item);
    }
  }
  return result;
}

extern "C" JNIEXPORT jstring JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativePreedit(
    JNIEnv* env, jobject, jlong value, jstring code) {
  const auto input = Utf8(env, code);
  const auto length = focus_core_preedit(Handle(value), input.c_str(), nullptr, 0);
  if (length == 0) return nullptr;
  std::string output(length, '\0');
  focus_core_preedit(Handle(value), input.c_str(), output.data(), output.size());
  return env->NewStringUTF(output.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeMergeSelectionCount(
    JNIEnv* env, jobject, jlong value, jstring word, jint count) {
  const auto text = Utf8(env, word);
  focus_core_merge_selection_count(Handle(value), text.c_str(), count);
}

extern "C" JNIEXPORT void JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeRecordSelection(
    JNIEnv* env, jobject, jlong value, jstring word) {
  const auto text = Utf8(env, word);
  focus_core_record_selection(Handle(value), text.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeImportLearning(
    JNIEnv* env, jobject, jlong value, jstring snapshot) {
  const auto data = Utf8(env, snapshot);
  return focus_core_import_learning(Handle(value), data.data(), data.size()) == 1;
}

extern "C" JNIEXPORT jstring JNICALL
Java_co_heyin_xiaozhu_ime_LearningMerger_merge(
    JNIEnv* env, jobject, jobjectArray snapshots) {
  if (snapshots == nullptr) return nullptr;
  std::vector<std::string> values;
  const jsize count = env->GetArrayLength(snapshots);
  values.reserve(static_cast<size_t>(count));
  for (jsize index = 0; index < count; ++index) {
    auto* item = static_cast<jstring>(env->GetObjectArrayElement(snapshots, index));
    if (item == nullptr) return nullptr;
    values.push_back(Utf8(env, item));
    env->DeleteLocalRef(item);
  }
  std::string merged;
  if (!focus_core::Core::MergeDeviceLearning(values, &merged)) return nullptr;
  return env->NewStringUTF(merged.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeFeedback(JNIEnv* env,jobject,jlong value,jstring raw,jstring chosen,jobjectArray skipped) {
  const auto code=Utf8(env,raw), word=Utf8(env,chosen);
  std::vector<std::string> words;
  const jsize count=skipped ? env->GetArrayLength(skipped) : 0;
  if(count>512) return nullptr;
  for(jsize i=0;i<count;++i) {
    auto item=static_cast<jstring>(env->GetObjectArrayElement(skipped,i));
    words.push_back(Utf8(env,item)); if(item) env->DeleteLocalRef(item);
  }
  std::vector<const char*> pointers; for(const auto& item:words) pointers.push_back(item.c_str());
  focus_core_record_candidate_choice(Handle(value),code.c_str(),word.c_str(),pointers.data(),pointers.size());
  const auto size=focus_core_export_candidate_feedback(Handle(value),nullptr,0);
  if(!size) return nullptr;
  std::string snapshot(size,'\0'); focus_core_export_candidate_feedback(Handle(value),snapshot.data(),size);
  return env->NewStringUTF(snapshot.c_str());
}
extern "C" JNIEXPORT jboolean JNICALL
Java_co_heyin_xiaozhu_ime_SharedInputCore_nativeImportFeedback(JNIEnv* env,jobject,jlong value,jstring snapshot) {
  const auto data=Utf8(env,snapshot);
  return focus_core_import_candidate_feedback(Handle(value),data.data(),data.size());
}
