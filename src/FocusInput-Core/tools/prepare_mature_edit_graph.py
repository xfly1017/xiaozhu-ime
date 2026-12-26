"""Prepare an isolated, reproducibly patched libime copy; preserve upstream baseline."""
import argparse
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
SOURCE = BASE/'libime-1.1.14'
DEST = BASE/'libime-edit-graph'
COMMIT = '92bf7144d31d42549d35e5db348dc79100cb2074'


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise ValueError('upstream patch anchor changed: '+old[:100])
    return text.replace(old, new)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--legacy-queue', action='store_true', help='Reproduce the pre-optimization queue for offline comparison only')
    parser.add_argument('--dest', help='Patch output tree. Default is the production edit-graph tree.')
    parser.add_argument('--manifest', help='Patch manifest path. Default is the production manifest.')
    options = parser.parse_args()
    global DEST
    if options.dest:
        DEST = Path(options.dest)
    manifest_path = Path(options.manifest) if options.manifest else BASE/'edit-graph-patch-manifest.json'
    revision = subprocess.check_output(['git', '-C', str(SOURCE), 'rev-parse', 'HEAD'], text=True).strip()
    dirty = subprocess.check_output(['git', '-C', str(SOURCE), 'status', '--porcelain'], text=True)
    if revision != COMMIT or dirty:
        raise ValueError('original libime source must match the clean pinned commit')
    if not DEST.exists():
        shutil.copytree(SOURCE, DEST, ignore=shutil.ignore_patterns('.git'))
    prefix = 'src/libime/pinyin/'
    changes = {}

    def patch(name, function):
        original = (SOURCE/prefix/name).read_text(encoding='utf-8')
        modified = function(original)
        (DEST/prefix/name).write_text(modified, encoding='utf-8')
        changes[name] = dict(original_sha256=hashlib.sha256(original.encode()).hexdigest(),
                             patched_sha256=hashlib.sha256(modified.encode()).hexdigest())

    flags = '''    EditSwap = 1 << 21,
    EditMissing = 1 << 22,
    EditExtra = 1 << 23,
    EditRepeated = 1 << 24,
'''
    patch('pinyinencoder.h', lambda t: replace_once(t, '    L_R = 1 << 20,\n', '    L_R = 1 << 20,\n'+flags))
    patch('pinyincorrectionprofile.h', lambda t: replace_once(t, '    Qwerty,\n', '    Qwerty,\n    GeneralEdits,\n'))
    helper = (ROOT/'tools/mature_native/edit_profile.inc').read_text(encoding='utf-8')

    def profile(t):
        t = replace_once(t, '#include <vector>', '#include <vector>\n#include <unordered_set>\n#include <algorithm>')
        t = replace_once(t, '    case BuiltinPinyinCorrectionProfile::Qwerty:',
                         '    case BuiltinPinyinCorrectionProfile::GeneralEdits:\n    case BuiltinPinyinCorrectionProfile::Qwerty:')
        t = replace_once(t, '} // namespace\n\nclass PinyinCorrectionProfilePrivate', helper+'\n} // namespace\n\nclass PinyinCorrectionProfilePrivate')
        return replace_once(t, '    : PinyinCorrectionProfile(getProfileMapping(profile)) {}',
                            '''    : PinyinCorrectionProfile(getProfileMapping(profile)) {
    if (profile == BuiltinPinyinCorrectionProfile::GeneralEdits) {
        addEditSyllables(d_ptr->pinyinMap_);
    }
}''')
    patch('pinyincorrectionprofile.cpp', profile)
    mask = '''.unset(PinyinFuzzyFlag::EditSwap)
                           .unset(PinyinFuzzyFlag::EditMissing)
                           .unset(PinyinFuzzyFlag::EditExtra)
                           .unset(PinyinFuzzyFlag::EditRepeated)'''
    edits_enabled = '''flags.test(PinyinFuzzyFlag::EditSwap) || flags.test(PinyinFuzzyFlag::EditMissing) ||
        flags.test(PinyinFuzzyFlag::EditExtra) || flags.test(PinyinFuzzyFlag::EditRepeated)'''

    def encoder(t):
        original_loop = '''        for (const auto &item :
             std::ranges::subrange(iterPair.first, iterPair.second)) {
            if (flags.test(item.flags())) {
                getFuzzy(result, {item.initial(), item.final()}, flags,
                         /*isSp=*/false,
                         [&adjuster, &item](PinyinFuzzyFlags flags) {
                             return adjuster(item.flags() | flags);
                         });
            }
        }'''
        preferred_loop = '''        for (int pass = 0; pass < 2; ++pass) {
            for (const auto &item : std::ranges::subrange(iterPair.first, iterPair.second)) {
                const auto baseFlags = item.flags()''' + mask + ''';
                const bool edited = baseFlags != item.flags();
                if (edited != (pass == 1)) { continue; }
                if (flags.test(item.flags())) {
                    getFuzzy(result, {item.initial(), item.final()}, flags,
                             /*isSp=*/false,
                             [&adjuster, &item](PinyinFuzzyFlags flags) {
                                 return adjuster(item.flags() | flags);
                             });
                }
            }
        }'''
        t = replace_once(t, original_loop, preferred_loop)
        t = replace_once(t, '    std::vector<PinyinFuzzyFlags> flagsToTry = {flags};',
                         '    const auto normalFlags = flags'+mask+';\n    std::vector<PinyinFuzzyFlags> flagsToTry = {normalFlags};')
        t = replace_once(t, 'flagsToTry.push_back(flags.unset(PinyinFuzzyFlag::Correction));',
                         'flagsToTry.push_back(normalFlags.unset(PinyinFuzzyFlag::Correction));')
        t = replace_once(t, 'flagsToTry.push_back(flags.unset(PinyinFuzzyFlag::AdvancedTypo)',
                         'flagsToTry.push_back(normalFlags.unset(PinyinFuzzyFlag::AdvancedTypo)')
        anchor = '    return result;\n}\n\nSegmentGraph PinyinEncoder::parseUserShuangpin'
        extra = '''    // Add edit edges in original input coordinates, preserving normal edges.
    if (profile && (''' + edits_enabled + ''')) {
        std::vector<std::vector<size_t>> edges(pinyin.size() + 1);
        for (size_t i = 0; i <= pinyin.size(); ++i) {
            for (const auto &node : result.nodes(i)) {
                for (const auto &next : node.nexts()) {
                    edges[i].push_back(next.index());
                }
            }
        }
        for (size_t from = 0; from < pinyin.size(); ++from) {
            for (size_t length = 1; length <= 7 && from + length <= pinyin.size(); ++length) {
                const auto segment = std::string_view(pinyin).substr(from, length);
                if (segment.find('\\'') != std::string_view::npos) {
                    break;
                }
                const auto matches = pinyinMap.equal_range(segment);
                for (const auto &entry : std::ranges::subrange(matches.first, matches.second)) {
                    const auto entryFlags = entry.flags();
                    if (flags.test(entryFlags) && entryFlags != entryFlags''' + mask + ''') {
                        edges[from].push_back(from + length);
                        break;
                    }
                }
            }
        }
        std::vector<bool> reachesEnd(pinyin.size() + 1), reachable(pinyin.size() + 1);
        reachesEnd.back() = true;
        for (size_t i = pinyin.size(); i-- > 0;) {
            for (const auto next : edges[i]) {
                if (reachesEnd[next]) { reachesEnd[i] = true; break; }
            }
        }
        reachable[0] = true;
        SegmentGraph connected(result.data());
        for (size_t i = 0; i < pinyin.size(); ++i) {
            if (!reachable[i]) { continue; }
            for (const auto next : edges[i]) {
                if (reachesEnd[next]) {
                    connected.addNext(i, next); reachable[next] = true;
                }
            }
        }
        if (!connected.checkGraph()) {
            throw std::runtime_error("experimental edit graph is disconnected");
        }
        return connected;
    }
'''
        return replace_once(t, anchor, extra+anchor)
    patch('pinyinencoder.cpp', encoder)

    def costs(t):
        anchor = '    if (flags.test(PinyinFuzzyFlag::AdvancedTypo)) {'
        extra = '''    // Provisional untrained costs; same-letter repeats differ from arbitrary extras.
    if (flags.test(PinyinFuzzyFlag::EditSwap)) {
        factor += 2; flags = flags.unset(PinyinFuzzyFlag::EditSwap);
    }
    if (flags.test(PinyinFuzzyFlag::EditMissing)) {
        factor += 4; flags = flags.unset(PinyinFuzzyFlag::EditMissing);
    }
    if (flags.test(PinyinFuzzyFlag::EditExtra)) {
        factor += 6; flags = flags.unset(PinyinFuzzyFlag::EditExtra);
    }
    if (flags.test(PinyinFuzzyFlag::EditRepeated)) {
        factor += 1; flags = flags.unset(PinyinFuzzyFlag::EditRepeated);
    }
'''
        t = replace_once(t, anchor, extra+anchor)
        if options.legacy_queue:
            return t
        t = replace_once(t, '''    // The match is done with a bfs.''',
                         '''    std::unordered_set<const SegmentGraphNode *> expandedNodes;
    // The match is done with a bfs.''')
        return replace_once(t, '''        // Push successors into the queue.''',
                            '''        if (!expandedNodes.insert(currentNode).second) {
            continue;
        }
        // Push successors into the queue.''')
    patch('pinyindictionary.cpp', costs)
    def context(t):
        range_anchor = '        auto beginSize = d->candidates_.size();'
        t = replace_once(t, range_anchor, '''        const bool rangeAware = d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::EditSwap);
        std::unordered_set<std::string> consumedCandidates;
        auto consumedKey = [](const std::string &word, size_t end) {
            return word + '\\0' + std::to_string(end);
        };
        for (const auto &candidate : d->candidates_) {
            if (!candidate.sentence().empty()) {
                consumedCandidates.insert(consumedKey(candidate.toString(), candidate.sentence().back()->to()->index()));
            }
        }
''' + range_anchor)
        t = t.replace('d->candidatesSet_.contains(latticeNode.word())',
                      '(rangeAware ? consumedCandidates.contains(consumedKey(latticeNode.word(), graphNode.index())) : d->candidatesSet_.contains(latticeNode.word()))')
        t = t.replace('d->candidatesSet_.insert(latticeNode.word());',
                      'd->candidatesSet_.insert(latticeNode.word());\n                        consumedCandidates.insert(consumedKey(latticeNode.word(), graphNode.index()));')
        t = t.replace('d->candidatesSet_.contains(fullWord)',
                      '(rangeAware ? consumedCandidates.contains(consumedKey(fullWord, graphNode.index())) : d->candidatesSet_.contains(fullWord))')
        t = t.replace('d->candidatesSet_.insert(fullWord);',
                      'd->candidatesSet_.insert(fullWord);\n                        consumedCandidates.insert(consumedKey(fullWord, graphNode.index()));')
        t = replace_once(t, '        const auto *bos = &graph.start();', '''        if (d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::EditSwap)) {
            std::sort(d->candidates_.begin(), d->candidates_.end(),
                      [](const SentenceResult &a, const SentenceResult &b) {
                          if (a.score() != b.score()) { return a.score() > b.score(); }
                          return a.toString() < b.toString();
                      });
        }
        const auto *bos = &graph.start();''')
        t = replace_once(t, '''                  std::greater<>());''', '''                  [d](const SentenceResult &a, const SentenceResult &b) {
                      if (!d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::EditSwap) || a.score() != b.score()) {
                          return a.score() > b.score();
                      }
                      const auto left = a.toString(), right = b.toString();
                      if (left != right) { return left < right; }
                      const auto end = [](const SentenceResult &value) {
                          return value.sentence().empty() ? size_t{0} : value.sentence().back()->to()->index();
                      };
                      return end(a) < end(b);
                  });''')
        anchor = '        auto beginSize = d->candidates_.size();'
        t = replace_once(t, anchor, '''        std::unordered_set<const LatticeNode *> supportedEditNodes;
        if (d->ime_->fuzzyFlags().test(PinyinFuzzyFlag::EditSwap)) {
            for (size_t n = 0; n < d->lattice_.sentenceSize(); ++n) {
                const auto &sentence = d->lattice_.sentence(n).sentence();
                supportedEditNodes.insert(sentence.begin(), sentence.end());
            }
        }
''' + anchor)
        t = replace_once(t, '''                                    .size() <= 2) {''',
                         '''                                    .size() <= 2 ||
                            supportedEditNodes.contains(&latticeNode)) {''')
        old = '''                        !static_cast<const PinyinLatticeNode &>(latticeNode)
                             .anyCorrectionOnPath()) {'''
        new = '''                        (!static_cast<const PinyinLatticeNode &>(latticeNode)
                              .anyCorrectionOnPath() ||
                         supportedEditNodes.contains(&latticeNode))) {'''
        return replace_once(t, old, new)
    patch('pinyincontext.cpp', context)
    graph_source = SOURCE/'src/libime/core/segmentgraph.cpp'
    original_graph = graph_source.read_text(encoding='utf-8')
    modified_graph = replace_once(original_graph,
        '''    q.emplace(&start(), &graph.start());
    while (!q.empty()) {
        auto [old, now] = q.top();
        q.pop();''',
        '''    q.emplace(&start(), &graph.start());
    std::unordered_set<const SegmentGraphNode *> visited;
    while (!q.empty()) {
        auto [old, now] = q.top();
        q.pop();
        if (!visited.insert(old).second) {
            continue;
        }''')
    (DEST/'src/libime/core/segmentgraph.cpp').write_text(modified_graph, encoding='utf-8')
    changes['../core/segmentgraph.cpp'] = dict(original_sha256=hashlib.sha256(original_graph.encode()).hexdigest(),
                                                patched_sha256=hashlib.sha256(modified_graph.encode()).hexdigest())
    core_source = SOURCE/'src/libime/core/decoder.cpp'
    original = core_source.read_text(encoding='utf-8')
    core_original_hash = hashlib.sha256(original.encode()).hexdigest()
    original = replace_once(original, '#include <chrono>', '#include <chrono>\n#include <cstdio>\n#include <cstdlib>')
    modified = replace_once(original, '''struct NBestNode {
''', '''// Stable semantic tie keys; never compare allocation addresses.
std::string stableNodeKey(const LatticeNode &node) {
    auto key = node.fullWord();
    key.push_back('\\0');
    key += node.word();
    key.push_back('\\0');
    for (const auto *point : node.path()) {
        key += point ? std::to_string(point->index()) : "boundary";
        key.push_back('/');
    }
    return key;
}

struct NBestNode {
''')
    modified = replace_once(modified, '''        return lhs->fn_ < rhs->fn_;''', '''        if (lhs->fn_ != rhs->fn_) { return lhs->fn_ < rhs->fn_; }
        auto key = [](const auto &value) -> const std::string & {
            if (value->tieKeyReady_) { return value->tieKey_; }
            auto result = stableNodeKey(*value->node_);
            auto next = value->next_;
            while (next) {
                result += stableNodeKey(*next->node_);
                result.push_back('\\0');
                next = next->next_;
            }
            value->tieKey_ = std::move(result);
            value->tieKeyReady_ = true;
            return value->tieKey_;
        };
        return key(lhs) > key(rhs);''')
    modified = replace_once(modified, '    std::shared_ptr<NBestNode> next_;',
                            '    std::shared_ptr<NBestNode> next_;\n    mutable std::string tieKey_;\n    mutable bool tieKeyReady_ = false;')
    modified = replace_once(modified, '''            return lhs->score() > rhs->score();''', '''            if (lhs->score() != rhs->score()) { return lhs->score() > rhs->score(); }
            if (lhs->word() != rhs->word()) { return lhs->word() < rhs->word(); }
            return lhs->cost() > rhs->cost();''')
    modified = replace_once(modified, '''                    return lhs.score() > rhs.score();''', '''                    if (lhs.score() != rhs.score()) { return lhs.score() > rhs.score(); }
                    return stableNodeKey(lhs) < stableNodeKey(rhs);''')
    modified = replace_once(modified, '''    LIBIME_DEBUG() << "Build Lattice: " << millisecondsTill(t0);''', '''    const auto traceBuild = std::chrono::steady_clock::now();
    LIBIME_DEBUG() << "Build Lattice: " << millisecondsTill(t0);''')
    modified = replace_once(modified, '''    LIBIME_DEBUG() << "Forward Search: " << millisecondsTill(t0);''', '''    const auto traceForward = std::chrono::steady_clock::now();
    LIBIME_DEBUG() << "Forward Search: " << millisecondsTill(t0);''')
    modified = replace_once(modified, '''    LIBIME_DEBUG() << "Backward Search: " << millisecondsTill(t0);''', '''    if (std::getenv("FOCUS_EDIT_STAGE_TIMING")) {
        size_t nodes = 0;
        for (const auto &entry : lattice) { nodes += entry.second.size(); }
        const auto now = std::chrono::steady_clock::now();
        std::fprintf(stderr, "EDIT_STAGES length=%zu nodes=%zu forward_ms=%.3f backward_ms=%.3f\\n",
                     graph.size(), nodes,
                     std::chrono::duration<double, std::milli>(traceForward - traceBuild).count(),
                     std::chrono::duration<double, std::milli>(now - traceForward).count());
    }
    LIBIME_DEBUG() << "Backward Search: " << millisecondsTill(t0);''')
    (DEST/'src/libime/core/decoder.cpp').write_text(modified, encoding='utf-8')
    changes['../core/decoder.cpp'] = dict(original_sha256=core_original_hash,
                                         patched_sha256=hashlib.sha256(modified.encode()).hexdigest())
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(dict(commit=COMMIT, legacy_queue=options.legacy_queue, files=changes), indent=2), encoding='utf-8')
    print('PREPARED_ISOLATED_EDIT_GRAPH', len(changes), 'FILES', flush=True)


if __name__ == '__main__':
    main()
