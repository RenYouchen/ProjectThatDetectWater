#pragma once

constexpr char kPage[] = R"HTML(<!DOCTYPE html>
<html lang="zh-Hant">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>YOLO 相機</title>
<style>
  :root { color-scheme: dark; }
  * { box-sizing: border-box; }
  body { margin: 0 auto; max-width: 900px; padding: 16px; background: #15181c; color: #eef1f4;
         font: 16px/1.5 system-ui, sans-serif; }
  h1 { font-size: 20px; margin: 0 0 12px; }
  #size { color: #b7c0ca; font-size: 14px; font-weight: 400; }
  h2 { font-size: 17px; margin: 28px 0 10px; }
  #preview { display: block; width: 100%; max-width: 640px; margin: 0 auto; aspect-ratio: 1; object-fit: contain; background: #000; border-radius: 8px; }
  .actions { display: flex; gap: 10px; margin-top: 12px; }
  button { font: inherit; font-weight: 600; min-height: 48px; padding: 0 20px; border: 0; border-radius: 8px;
           background: #343b44; color: inherit; cursor: pointer; }
  #shoot { flex: 1; background: #ffd23f; color: #1b1b1b; }
  #burst[aria-pressed=true] { background: #d8433b; color: #fff; }
  button:disabled { opacity: .5; cursor: default; }
  button:focus-visible, a:focus-visible { outline: 3px solid #7cc4ff; outline-offset: 2px; }
  #status { min-height: 24px; margin: 10px 0 0; color: #b7c0ca; }
  #status.error { color: #ff9088; }
  #photos { display: grid; grid-template-columns: repeat(auto-fill, minmax(150px, 1fr)); gap: 10px; }
  #photos a { color: #b7c0ca; font-size: 13px; text-decoration: none; }
  #photos img { display: block; width: 100%; aspect-ratio: 1; object-fit: contain; background: #252a30; border-radius: 6px; }
  #more { width: 100%; margin-top: 14px; }
</style>
</head>
<body>
<h1>YOLO 相機 <span id="size"></span></h1>
<img id="preview" alt="相機即時畫面">
<div class="actions">
  <button id="shoot">拍照</button>
  <button id="burst" aria-pressed="false">開始連拍</button>
</div>
<p id="status" role="status"></p>
<h2>記憶卡照片 <span id="total"></span></h2>
<div id="photos"></div>
<button id="more" hidden>載入更多</button>
<script>
const $ = (id) => document.getElementById(id);
const wait = (ms) => new Promise((done) => setTimeout(done, ms));
let total = 0;
let bursting = false;
let busy = false;

function show(message, isError = false) {
  $('status').textContent = message;
  $('status').className = isError ? 'error' : '';
}

async function api(path, options) {
  let response;
  try {
    response = await fetch(path, { ...options, signal: AbortSignal.timeout(15000) });
  } catch {
    throw new Error('連不到相機，請確認電源與 Wi-Fi');
  }
  const body = await response.json().catch(() => ({}));
  if (!response.ok) throw new Error(body.error || `相機回應錯誤 ${response.status}`);
  return body;
}

function photoLink(name) {
  const link = document.createElement('a');
  link.href = `/photos/${name}`;
  link.target = '_blank';
  const image = document.createElement('img');
  image.loading = 'lazy';
  image.src = link.href;
  image.alt = '';
  link.append(image, name);
  return link;
}

function updateTotal() {
  $('total').textContent = `（${total} 張）`;
  $('more').hidden = $('photos').children.length >= total;
}

async function capture() {
  const { name } = await api('/api/capture', { method: 'POST' });
  $('photos').prepend(photoLink(name));
  total++;
  updateTotal();
  show(`已存到記憶卡：${name}`);
}

async function shootOnce() {
  if (busy) return;
  busy = true;
  $('shoot').disabled = $('burst').disabled = true;
  try { await capture(); } catch (error) { show(error.message, true); }
  $('shoot').disabled = $('burst').disabled = false;
  busy = false;
}

function setBursting(on) {
  bursting = on;
  $('burst').setAttribute('aria-pressed', on);
  $('burst').textContent = on ? '停止連拍' : '開始連拍';
  $('shoot').disabled = on;
}

async function toggleBurst() {
  if (bursting) return setBursting(false);
  if (busy) return;
  busy = true;
  setBursting(true);
  try {
    while (bursting) {
      await capture();
      await wait(500);
    }
  } catch (error) {
    show(error.message, true);
  }
  setBursting(false);
  busy = false;
}

async function loadPhotos() {
  $('more').disabled = true;
  try {
    const page = await api(`/api/photos?offset=${$('photos').children.length}`);
    // 用 BOOT 鍵拍照會讓清單往後移，所以略過已顯示的照片
    const shown = new Set([...$('photos').children].map((link) => link.textContent));
    $('photos').append(...page.photos.filter((name) => !shown.has(name)).map(photoLink));
    total = page.total;
    updateTotal();
  } catch (error) {
    show(error.message, true);
  }
  $('more').disabled = false;
}

async function runPreview() {
  while (true) {
    if (document.hidden) { await wait(500); continue; }
    const loaded = await new Promise((done) => {
      $('preview').onload = () => {
        $('size').textContent = `${$('preview').naturalWidth}×${$('preview').naturalHeight}`;
        done(true);
      };
      $('preview').onerror = () => done(false);
      $('preview').src = `/preview.jpg?t=${Date.now()}`;
    });
    await wait(loaded ? 50 : 1500);
  }
}

$('shoot').onclick = shootOnce;
$('burst').onclick = toggleBurst;
$('more').onclick = loadPhotos;
loadPhotos().then(runPreview);
</script>
</body>
</html>
)HTML";
