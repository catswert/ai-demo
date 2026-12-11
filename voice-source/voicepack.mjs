// Packs the data files the two voices read into site/voice.pack:
//   eSpeak NG's compiled English data (5 files), its en-US language file and
//   Him's "tuned rasp" voice file: the seven files the boards embed;
//   sanoTTS e12nano's two weight files (Emily).
// Format: 'HVP1', u32 count, then per file u16 name length, name, u32 size, bytes.
//   node tools/voicepack.mjs <firmware folder> <out file>
import { readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [fw, out] = process.argv.slice(2);
const tp = join(fw, 'third_party');
const list = [
  ['phontab', join(tp, 'espeak-data/phontab')],
  ['phonindex', join(tp, 'espeak-data/phonindex')],
  ['phondata', join(tp, 'espeak-data/phondata')],
  ['intonations', join(tp, 'espeak-data/intonations')],
  ['en_dict', join(tp, 'espeak-data/en_dict')],
  ['lang/gmw/en-US', join(tp, 'espeak-data/en-US')],
  ['voices/!v/him_rasp', join(fw, 'voice_samples/espeak_variants/him_rasp')],
  ['front_q8.bin', join(tp, 'sanotts/front_q8.bin')],
  ['model_q8.bin', join(tp, 'sanotts/model_q8.bin')],
];
const parts = [Buffer.from('HVP1'), Buffer.alloc(4)];
parts[1].writeUInt32LE(list.length);
for (const [name, path] of list) {
  const data = readFileSync(path), head = Buffer.alloc(2 + name.length + 4);
  head.writeUInt16LE(name.length, 0);
  head.write(name, 2, 'latin1');
  head.writeUInt32LE(data.length, 2 + name.length);
  parts.push(head, data);
}
writeFileSync(out, Buffer.concat(parts));
console.log('voice.pack: ' + list.length + ' files, ' + Buffer.concat(parts).length + ' bytes');
