"""Build an isolated libime NineKey proof of concept; never patch production trees."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / 'build/mature-engine-baseline'
OUT = BASE / 'ninekey-prototype'
SOURCE = BASE / 'libime-edit-graph'


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError('patch anchor changed: ' + old[:100])
    return text.replace(old, new)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--patch-only', action='store_true', help='Write the patched tree and manifest, then stop before configuring a build.')
    parser.add_argument('--dest', help='NineKey output directory. Default is the production prototype directory.')
    parser.add_argument('--source', help='Edit-graph tree to copy. Default is the production edit-graph tree.')
    parser.add_argument('--manifest', help='NineKey manifest path. Default is dest/source-manifest.json.')
    options = parser.parse_args()
    global OUT, SOURCE
    if options.dest:
        OUT = Path(options.dest)
    if options.source:
        SOURCE = Path(options.source)
    OUT.mkdir(parents=True, exist_ok=True)
    dest = OUT / 'libime'
    if not dest.exists():
        shutil.copytree(SOURCE, dest)
    manifest = {}

    def patch(name, transform):
        relative = 'src/libime/pinyin/' + name
        original = (SOURCE / relative).read_text(encoding='utf-8')
        modified = transform(original)
        (dest / relative).write_text(modified, encoding='utf-8')
        manifest[name] = {'source': hashlib.sha256(original.encode()).hexdigest(),
                          'prototype': hashlib.sha256(modified.encode()).hexdigest()}

    patch('pinyinencoder.h', lambda t: replace(t, '    L_R = 1 << 20,',
        '    NineKey = 1 << 25,\n    NineKeyPartial = 1 << 26,\n    L_R = 1 << 20,'))
    patch('pinyincorrectionprofile.h', lambda t: replace(t, '    GeneralEdits,',
        '    GeneralEdits,\n    NineKey,'))
    def profile(t):
        return replace(t, '        addEditSyllables(d_ptr->pinyinMap_);\n    }', '''        addEditSyllables(d_ptr->pinyinMap_);
    }
    if (profile == BuiltinPinyinCorrectionProfile::NineKey) {
        static constexpr char keys[] = "22233344455566677778889999";
        for (const auto &entry : getPinyinMapV2()) {
            if (entry.flags() || entry.final() == PinyinFinal::Invalid) continue;
            std::string digits;
            for (char ch : entry.pinyin()) {
                if (ch < 'a' || ch > 'z') { digits.clear(); break; }
                digits += keys[ch - 'a'];
            }
            if (!digits.empty()) d_ptr->pinyinMap_.insert(PinyinEntry(
                digits.c_str(), entry.initial(), entry.final(), PinyinFuzzyFlag::None));
            for (size_t length = 1; length < digits.size(); ++length)
                d_ptr->pinyinMap_.insert(PinyinEntry(digits.substr(0, length).c_str(),
                    entry.initial(), entry.final(), PinyinFuzzyFlag::NineKeyPartial));
        }
    }''')
    patch('pinyincorrectionprofile.cpp', profile)
    def encoder(t):
        t = replace(t, '                const auto baseFlags = item.flags().unset(PinyinFuzzyFlag::EditSwap)',
            '''                if (flags.test(PinyinFuzzyFlag::NineKey) &&
                    item.flags().test(PinyinFuzzyFlag::NineKeyPartial) &&
                    hasMatchInMap(map, pinyin, PinyinFuzzyFlag::None)) continue;
                const auto baseFlags = item.flags().unset(PinyinFuzzyFlag::EditSwap)''')
        t = replace(t, '    auto iter = initialMap.right.find(pinyin);', '''    if (flags.test(PinyinFuzzyFlag::NineKey) && pinyin.size() == 1 &&
        pinyin.front() >= '2' && pinyin.front() <= '9') {
        static constexpr char keys[] = "22233344455566677778889999";
        for (const auto &entry : initialMap.right) {
            if (entry.first.size() == 1 && entry.first.front() >= 'a' &&
                entry.first.front() <= 'z' &&
                keys[entry.first.front() - 'a'] == pinyin.front()) {
                getFuzzy(result, {entry.second, PinyinFinal::Invalid}, flags,
                         /*isSp=*/false, adjuster);
            }
        }
    }

    auto iter = initialMap.right.find(pinyin);''')
        return replace(t, '    const auto &pinyinMap = profile ? profile->pinyinMap() : getPinyinMapV2();', '''    const auto &pinyinMap = profile ? profile->pinyinMap() : getPinyinMapV2();
    if (flags.test(PinyinFuzzyFlag::NineKey)) {
        // Preserve raw-key coordinates and every valid syllable segmentation.
        std::vector<std::vector<size_t>> edges(pinyin.size() + 1);
        for (size_t start = 0; start < pinyin.size(); ++start) {
            if (pinyin[start] == '\\'') { edges[start].push_back(start + 1); continue; }
            for (size_t length = 1; length <= 6 && start + length <= pinyin.size(); ++length) {
                auto part = std::string_view(pinyin).substr(start, length);
                if (part.find('\\'') != std::string_view::npos) break;
                if (hasMatchInMap(pinyinMap, part, PinyinFuzzyFlag::None))
                    edges[start].push_back(start + length);
                else if (start + length == pinyin.size() &&
                         hasMatchInMap(pinyinMap, part, PinyinFuzzyFlag::NineKeyPartial))
                    edges[start].push_back(start + length);
            }
            // Keep unmatched/incomplete keys visible without inventing a reading.
            edges[start].push_back(start + 1);
        }
        for (size_t start = 0; start < pinyin.size(); ++start)
            for (auto end : edges[start]) result.addNext(start, end);
        return result;
    }''')
    patch('pinyinencoder.cpp', encoder)
    patch('pinyindictionary.cpp', lambda t: replace(t,
        'pinyin, context.correctionProfile_.get(), context.flags_);',
        'pinyin, context.correctionProfile_.get(),\n'
        '                  &currentNode == &graph.end() ? context.flags_ :\n'
        '                  context.flags_.unset(PinyinFuzzyFlag::NineKeyPartial));'))
    patch('pinyinmatchstate.cpp', lambda t: replace(t,
        'if (d->context_->ime()->fuzzyFlags().test(PinyinFuzzyFlag::Correction)) {',
        'if (d->context_->ime()->fuzzyFlags().test(PinyinFuzzyFlag::Correction) ||\n'
        '        d->context_->ime()->fuzzyFlags().test(PinyinFuzzyFlag::NineKey)) {'))
    # Readings must come from the winning lattice node, not a second dictionary.
    def context(t):
        # Deduplication keeps the first word/end match. Select that path by
        # semantic keys, never lattice allocation or unordered traversal order.
        anchor = '                for (const auto &latticeNode : d->lattice_.nodes(&graphNode)) {'
        stable = '''                std::vector<const PinyinLatticeNode *> orderedNodes;
                for (const auto &item : d->lattice_.nodes(&graphNode)) {
                    orderedNodes.push_back(&static_cast<const PinyinLatticeNode &>(item));
                }
                std::sort(orderedNodes.begin(), orderedNodes.end(), [](const auto *a, const auto *b) {
                    if (a->score() != b->score()) return a->score() > b->score();
                    if (a->word() != b->word()) return a->word() < b->word();
                    if (a->encodedPinyin() != b->encodedPinyin()) return a->encodedPinyin() < b->encodedPinyin();
                    if (a->fullWord() != b->fullWord()) return a->fullWord() < b->fullWord();
                    return a->from()->index() < b->from()->index();
                });
                for (const auto *orderedNode : orderedNodes) {
                    const auto &latticeNode = *orderedNode;'''
        if t.count(anchor) != 3:
            raise ValueError('NineKey lattice traversal anchors changed')
        t = t.replace(anchor, stable)
        t = replace(t, '                if (!first) {', '''                if (d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::NineKey) &&
                    d->segs_.segment((*iter)->index(),(*std::next(iter))->index()) == "'") continue;
                if (!first) {''')
        t = replace(t, '        SegmentGraph newGraph;', '''        // Terminal-only NineKey matching changes when appending/deleting.
        // Prototype correctness first: do not reuse stale terminal match caches.
        if (d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::NineKey)) {
            d->lattice_.clear();
            d->matchState_.clear();
        }
        SegmentGraph newGraph;''')
        return replace(t,
        '                std::string actualPinyin;\n                if (!syls.empty() && !syls.front().second.empty()) {', '''                std::string actualPinyin;
                if (d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::NineKey)) {
                    auto encoded = node->as<PinyinLatticeNode>().encodedPinyin();
                    size_t nth = 0;
                    for(auto previous=node->path().begin();previous<iter;++previous)
                        if(d->segs_.segment((*previous)->index(),(*std::next(previous))->index())!="'")++nth;
                    if (size_t(nth * 2 + 2) <= encoded.size()) {
                        actualPinyin = PinyinEncoder::decodeFullPinyin(encoded.substr(nth * 2, 2));
                        // Unfinished last syllables display only keys actually typed.
                        if (pinyin.find_first_not_of("23456789") == std::string_view::npos)
                            actualPinyin.resize(std::min(actualPinyin.size(), pinyin.size()));
                    }
                } else if (!syls.empty() && !syls.front().second.empty()) {''')
    patch('pinyincontext.cpp', context)
    bridge = OUT / 'bridge'
    bridge.mkdir(exist_ok=True)
    for path in (ROOT / 'tools/mature_native').iterdir():
        if path.is_file(): shutil.copy2(path, bridge / path.name)
    shutil.copy2(ROOT/'tools/ninekey_eval/android_probe.cpp',bridge/'android_probe.cpp')
    cmake_path=bridge/'CMakeLists.txt'
    cmake_path.write_text(cmake_path.read_text(encoding='utf-8')+'''
add_executable(mature_ninekey_device_probe android_probe.cpp)
target_link_libraries(mature_ninekey_device_probe PRIVATE mature_session_bridge)
target_compile_features(mature_ninekey_device_probe PRIVATE cxx_std_20)
''',encoding='utf-8')
    path = bridge / 'bridge.cpp'
    text = path.read_text(encoding='utf-8')
    text = replace(text, 'struct fm_session {', '''struct fm_phonetic_undo {size_t begin;std::string replacement,original;size_t selected;};
struct fm_session {
  std::vector<fm_phonetic_undo> phoneticUndo;''')
    text = replace(text, '  if(x.context->selectedLength())x.context->cancel();', '''  if(!x.phoneticUndo.empty()&&x.context->selectedLength()==x.phoneticUndo.back().selected){
    const auto undo=x.phoneticUndo.back();
    const auto raw=x.context->userInput();
    if(raw.compare(undo.begin,undo.replacement.size(),undo.replacement)!=0)
      throw std::logic_error("phonetic undo range changed");
    const auto cursor=x.context->cursor();
    x.context->erase(undo.begin,undo.begin+undo.replacement.size());
    x.context->setCursor(undo.begin);x.context->type(std::string_view(undo.original));
    x.context->setCursor(std::min(x.context->size(),cursor>=undo.begin+undo.replacement.size()?cursor-undo.replacement.size()+undo.original.size():undo.begin+undo.original.size()));
    x.phoneticUndo.pop_back();
  }else if(x.context->selectedLength())x.context->cancel();''')
    text = text.replace('x.context->clear();','x.context->clear();x.phoneticUndo.clear();')
    text = replace(text, '#include <unistd.h>', '#include <unistd.h>\n#include <fcntl.h>\n#include <atomic>')
    text = replace(text, '#else\n  const bool saved=fcitx::StandardPaths::global().safeSave', '''#elif defined(__ANDROID__)
  static std::atomic<uint64_t> sequence{0};
  auto temporary=target;
  temporary += ".tmp-"+std::to_string(getpid())+"-"+std::to_string(++sequence);
  int fd=::open(temporary.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
  if(fd<0)throw std::runtime_error("snapshot temporary open failed");
  try {
    size_t offset=0;
    while(offset<bytes.size()) {
      auto written=::write(fd,bytes.data()+offset,bytes.size()-offset);
      if(written<=0)throw std::runtime_error("snapshot write failed");
      offset+=size_t(written);
    }
    if(::fsync(fd)!=0)throw std::runtime_error("snapshot flush failed");
    int closed=::close(fd);fd=-1;
    if(closed!=0)throw std::runtime_error("snapshot close failed");
    if(::rename(temporary.c_str(),target.c_str())!=0)throw std::runtime_error("snapshot replace failed");
  }catch(...) {if(fd>=0)::close(fd);::unlink(temporary.c_str());throw;}
#else
  const bool saved=fcitx::StandardPaths::global().safeSave''')
    text = replace(text, '  uint64_t generation=1;', '  uint64_t generation=1;\n  bool nineKey=false;')
    text = replace(text, '      2;\n#else', '      3;\n#else')
    text = replace(text, '    if(profile==2)builtin=libime::BuiltinPinyinCorrectionProfile::GeneralEdits;',
        '    if(profile==2)builtin=libime::BuiltinPinyinCorrectionProfile::GeneralEdits;\n'
        '    if(profile==3)builtin=libime::BuiltinPinyinCorrectionProfile::NineKey;')
    text = replace(text, '    auto enabled=flags|libime::PinyinFuzzyFlag::Correction;',
        '    auto enabled=profile==3 ? libime::PinyinFuzzyFlags{libime::PinyinFuzzyFlag::NineKey,libime::PinyinFuzzyFlag::NineKeyPartial} : flags|libime::PinyinFuzzyFlag::Correction;')
    text = replace(text, '  const auto alphabet=x.english?',
        '  const auto alphabet=x.nineKey?"abcdefghijklmnopqrstuvwxyz23456789\'":x.english?')
    text = replace(text, '  ++x.generation;return 1;\n});}\nextern "C" FM_API int fm_cursor',
        '  x.nineKey=profile==3;\n  ++x.generation;return 1;\n});}\nextern "C" FM_API int fm_cursor')
    text += '''
extern "C" FM_API size_t fm_candidate_pinyin(fm_session* s,size_t index,uint64_t generation,char* out,size_t cap){
  return call(s,[&](auto& x)->size_t{
    if(generation!=x.generation)throw std::invalid_argument("stale candidate generation");
    return copy(x.context->candidateFullPinyin(candidate(x,index)),out,cap);
  });
}
'''
    text += (ROOT/'tools/ninekey_eval/phonetic_extension.inc').read_text(encoding='utf-8')
    text += (ROOT/'tools/ninekey_eval/android_product.inc').read_text(encoding='utf-8')
    path.write_text(text, encoding='utf-8')
    manifest_path = Path(options.manifest) if options.manifest else OUT / 'source-manifest.json'
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    if options.patch_only:
        print('NINEKEY_PATCH_ONLY', len(manifest), 'FILES', flush=True)
        return
    prefix, sdk = BASE / 'msys2/clang64', BASE / 'windows-sdk'
    cmake = 'D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    ninja = 'D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
    env = dict(os.environ)
    env['PATH'] = str(prefix / 'bin') + ';' + str(sdk / 'bin') + ';' + env.get('PATH', '')
    env['PKG_CONFIG_PATH'] = str(prefix / 'lib/pkgconfig')
    commands = [[cmake, '-S', str(bridge), '-B', str(OUT / 'native'), '-G', 'Ninja',
        '-DLIBIME_SOURCE_DIR=' + str(dest), '-DFM_EXPERIMENTAL_EDIT_GRAPH=ON',
        '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_MAKE_PROGRAM=' + ninja,
        '-DCMAKE_CXX_FLAGS=-fexperimental-library', '-DCMAKE_C_COMPILER=' + str(prefix / 'bin/clang.exe'),
        '-DCMAKE_CXX_COMPILER=' + str(prefix / 'bin/clang++.exe'),
        '-DCMAKE_PREFIX_PATH=' + str(prefix) + ';' + str(sdk),
        '-DENABLE_TEST=OFF', '-DENABLE_DATA=OFF', '-DENABLE_TOOLS=OFF', '-DBUILD_SHARED_LIBS=ON'],
        [cmake, '--build', str(OUT / 'native'), '--target', 'mature_session_bridge', '-j', '4']]
    for i, command in enumerate(commands):
        log = OUT / f'build-{i}.log'
        with log.open('w', encoding='utf-8') as output:
            run = subprocess.run(command, env=env, stdout=output, stderr=subprocess.STDOUT)
        print('BUILD_STEP', i, run.returncode, flush=True)
        if run.returncode:
            print(log.read_text(encoding='utf-8')[-9000:])
            raise SystemExit(run.returncode)


if __name__ == '__main__':
    main()
