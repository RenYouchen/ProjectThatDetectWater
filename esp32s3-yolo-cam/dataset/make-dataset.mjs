// 把已標註的照片整理成 Ultralytics YOLO 物件偵測資料集
// 用法：node dataset/make-dataset.mjs（可用 PHOTO_DIR、DATASET_DIR 覆寫）
// photos/ 需要有 classes.txt（每行一個類別），以及和照片同名的 .txt 標註檔。
// 空白的 .txt 代表畫面中沒有目標；沒有 .txt 的照片視為尚未標註，會略過。
import { copyFile, mkdir, readdir, readFile, writeFile } from 'node:fs/promises';
import { join } from 'node:path';

const PHOTO_DIR = process.env.PHOTO_DIR ?? join(import.meta.dirname, 'photos');
const DATASET_DIR = process.env.DATASET_DIR ?? join(import.meta.dirname, 'datasets');
const VAL_RATIO = 0.2;
const GROUP_GAP_MS = 10_000;

function fail(message) {
  console.error(message);
  process.exit(1);
}

function parseName(file) {
  // 存在 microSD 卡的照片：g<組號>_<序號>.jpg，同組號就是同一組
  const card = file.match(/^(g\d{5})_\d{4,}\.jpg$/);
  if (card) return { file, scene: card[1], time: 0 };

  // 經 Wi-Fi 接收的照片：<場景>_<日期>_<時間>.jpg
  const m = file.match(/^(.+)_(\d{4})-(\d\d)-(\d\d)_(\d\d)-(\d\d)-(\d\d)-(\d{3})\.jpg$/);
  if (!m) return null;
  const [y, mo, d, h, mi, s, ms] = m.slice(2).map(Number);
  return { file, scene: m[1], time: new Date(y, mo - 1, d, h, mi, s, ms).getTime() };
}

function labelErrors(text, classCount) {
  return text.split(/\r?\n/).flatMap((line, i) => {
    if (!line.trim()) return [];
    const values = line.trim().split(/\s+/).map(Number);
    const [cls, x, y, w, h] = values;
    const valid = values.length === 5
      && Number.isInteger(cls) && cls >= 0 && cls < classCount
      && [x, y, w, h].every((n) => n >= 0 && n <= 1) && w > 0 && h > 0;
    return valid ? [] : [`第 ${i + 1} 行：${line}`];
  });
}

// 連拍的照片幾乎相同，要放在同一邊，否則驗證成績會虛高
function groupPhotos(photos) {
  const sorted = photos.toSorted((a, b) => a.scene.localeCompare(b.scene) || a.time - b.time);
  const groups = [];
  let previous;
  for (const photo of sorted) {
    if (previous?.scene === photo.scene && photo.time - previous.time <= GROUP_GAP_MS) {
      groups.at(-1).push(photo);
    } else {
      groups.push([photo]);
    }
    previous = photo;
  }
  return groups;
}

function shuffle(items) {
  for (let i = items.length - 1; i > 0; i--) {
    const j = Math.floor(Math.random() * (i + 1));
    [items[i], items[j]] = [items[j], items[i]];
  }
  return items;
}

const files = await readdir(PHOTO_DIR).catch(() => fail(`找不到照片資料夾：${PHOTO_DIR}`));
const classText = await readFile(join(PHOTO_DIR, 'classes.txt'), 'utf8')
  .catch(() => fail(`請先建立 ${join(PHOTO_DIR, 'classes.txt')}，每行一個類別`));
const classes = classText.split(/\r?\n/).map((line) => line.trim()).filter(Boolean);
if (classes.length === 0) fail('classes.txt 是空的');

const labelled = [];
const problems = [];
let unlabelled = 0;
for (const file of files.filter((name) => name.endsWith('.jpg') && !name.startsWith('.'))) {
  const photo = parseName(file);
  if (!photo) {
    problems.push(`${file}：檔名不是相機或接收程式產生的格式`);
    continue;
  }
  const label = file.replace(/\.jpg$/, '.txt');
  if (!files.includes(label)) {
    unlabelled++;
    continue;
  }
  const errors = labelErrors(await readFile(join(PHOTO_DIR, label), 'utf8'), classes.length);
  problems.push(...errors.map((error) => `${label} ${error}`));
  labelled.push({ ...photo, label });
}
if (problems.length > 0) fail(`請先修正以下問題：\n${problems.join('\n')}`);

const groups = shuffle(groupPhotos(labelled));
if (groups.length < 2) {
  fail(`已標註的照片只有 ${groups.length} 組，至少要 2 組才能分成 train 和 val（10 秒內接連拍的算同一組）`);
}

const splits = { train: [], val: [] };
const valTarget = labelled.length * VAL_RATIO;
groups.forEach((group, i) => {
  const toVal = i === 0 || (i < groups.length - 1 && splits.val.length + group.length <= valTarget);
  splits[toVal ? 'val' : 'train'].push(...group);
});

const now = new Date();
const stamp = new Date(now - now.getTimezoneOffset() * 60_000).toISOString().slice(0, 23).replace(/[:.]/g, '-');
const output = join(DATASET_DIR, stamp);
for (const [split, photos] of Object.entries(splits)) {
  await mkdir(join(output, 'images', split), { recursive: true });
  await mkdir(join(output, 'labels', split), { recursive: true });
  for (const { file, label } of photos) {
    await copyFile(join(PHOTO_DIR, file), join(output, 'images', split, file));
    await copyFile(join(PHOTO_DIR, label), join(output, 'labels', split, label));
  }
}
const names = classes.map((name, i) => `  ${i}: ${JSON.stringify(name)}`).join('\n');
const yaml = join(output, 'data.yaml');
await writeFile(yaml, `path: ${JSON.stringify(output)}\ntrain: images/train\nval: images/val\nnames:\n${names}\n`);

console.log(`train ${splits.train.length} 張、val ${splits.val.length} 張，略過未標註 ${unlabelled} 張`);
console.log(yaml);
