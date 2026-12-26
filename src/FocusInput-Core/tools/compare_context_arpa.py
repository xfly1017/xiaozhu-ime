"""Offline comparison only; does not install or redistribute the reference model."""
from pathlib import Path
import itertools

ROOT=Path(__file__).resolve().parents[1]
CASES=[['距离','有点','远'],['距离','有','电源'],['附近','有','电源'],['附近','有点','远']]
words=set(itertools.chain.from_iterable(CASES))
grams={};section=0
with (ROOT/'build/lm_sc.arpa').open(encoding='utf-8') as source:
 for line in source:
  if line.startswith('\\'):
   if '-grams:' in line:section=int(line[1])
   else:section=0
   continue
  fields=line.rstrip().split('\t')
  if not section or len(fields)<2:continue
  tokens=tuple(fields[1].split())
  if all(token in words for token in tokens):
   grams[tokens]=(float(fields[0]),float(fields[2]) if len(fields)>2 else 0.)
def probability(tokens):
 if tokens in grams:return grams[tokens][0]
 if len(tokens)==1:return -99.
 return grams.get(tokens[:-1],(0.,0.))[1]+probability(tokens[1:])
for case in CASES:
 score=sum(probability(tuple(case[max(0,i-2):i+1])) for i in range(1,len(case)))
 print(' / '.join(case),round(score,4),'log10 conditional probability (larger is better)')
