/* SPDX-License-Identifier: Apache-2.0 */
import {capacity, fullHeight, slots, word, u14, hash, packMidi, unpackMidi, bundle, unpackBundle,
        encodeAsset, decodeAsset} from './codec.mjs';
import {font5x7, font5x7Lower} from './font.mjs';

const $ = id => document.getElementById(id);
const prefix = [0x7d, 0x4e, 0x42, 1];
const commands = {info: 0x61, read: 0x62, begin: 0x63, write: 0x64, commit: 0x65,
                  titleGet: 0x67, titleSet: 0x68, modeGet: 0x69, modeSet: 0x6a};
const titleMax = 8, patchNameMax = 16, samplePatchName = 'Clean Crunch 01';
const errors = {1: '체크섬 오류', 2: '전송 길이 오류', 3: '잘못된 값', 4: '이 펌웨어는 이미지 업로드를 지원하지 않아요', 5: '기기 사용 중'};
let selected = 0, limit = capacity, stored = slots.map(() => null), drafts = new Map();
const latestFormat = 3;
let format = latestFormat, preferHeader = false;
let midi, session, busy = false, timer;
// storedTitle: null = firmware without title support (or not connected yet).
let storedTitle = null, titleSupported = false;
// storedMode: 0 custom text, 1 GT-1000 patch name; null = firmware without the mode.
let storedMode = null, deviceName = '';
const lcdTemplate = new Image();
const previewStyle = $('previewStyle');
const files = new Map();
const current = () => stored.map((bytes, i) => drafts.has(i) ? drafts.get(i) : bytes);
const bytesLabel = value => new Intl.NumberFormat('ko-KR').format(value) + ' B';
const checksum = bytes => -bytes.reduce((sum,b) => sum+b, 0) & 127;
const from14 = (bytes, i) => bytes[i] | bytes[i+1] << 7;
const includesHeader = bytes => bytes && bytes[2] * slots[1].width === fullHeight * (word(bytes, 0) & 4095);
const cleanTitle = text => [...text.toUpperCase()].filter(c => c in font5x7).join('').slice(0, titleMax).trimEnd();
const draftTitle = () => cleanTitle($('title').value);
const titleChanged = () => titleSupported && draftTitle() !== storedTitle;
const draftMode = () => Number(document.querySelector('input[name=titleMode]:checked').value);
const modeChanged = () => storedMode !== null && draftMode() !== storedMode;
const setMode = mode => { document.querySelector(`input[name=titleMode][value="${mode}"]`).checked = true; };
const needsNewFirmware = (bytes, i) => bytes && ((bytes[1] & 240) || (i === 1 && includesHeader(bytes)));

function status(message, error = false) {
  $('status').textContent = message;
  $('status').classList.toggle('error', error);
}

class MidiSession {
  constructor(input, output) {
    this.input = input;
    this.output = output;
    this.seq = 0;
  }

  request(command, payload = [], timeout = 2000) {
    const seq = this.seq = this.seq % 127 + 1;
    const body = [1,command,seq,...payload];
    return new Promise((resolve,reject) => {
      let task;
      const finish = (error, value) => {
        clearTimeout(task);
        this.input.removeEventListener('midimessage', receive);
        if (error) reject(error); else resolve(value);
      };
      const receive = ({data}) => {
        if (data.length < 9 || data[0] !== 240 || data.at(-1) !== 247 ||
            !prefix.every((b,i) => data[i+1] === b) || data[5] !== command || data[6] !== seq) return;
        if (checksum(data.slice(4,-2)) !== data.at(-2)) return finish(Error('응답 체크섬 오류'));
        if (data[7]) return finish(Error(errors[data[7]] || '기기 오류 (' + data[7] + ')'));
        finish(null, data.slice(8,-2));
      };
      task = setTimeout(() => finish(Error('기기 응답을 받지 못했어요')), timeout);
      this.input.addEventListener('midimessage', receive);
      try { this.output.send([240,...prefix.slice(0,3),...body,checksum(body),247]); }
      catch (error) { finish(error); }
    });
  }
}

function controls() {
  const assets = current();
  const size = assets.reduce((sum, bytes) => sum + (bytes?.length || 0), 24);
  const headerFilled = !!includesHeader(assets[1]);
  const requiresUpdate = (format < 2 && assets.some(needsNewFirmware)) ||
                         (format === 2 && headerFilled && !!assets[0]);
  $('device').textContent = session ? session.output.name : 'USB 연결 대기';
  $('device').classList.toggle('connected', !!session);
  $('connect').textContent = session ? '다시 연결' : '기기 연결';
  $('connect').disabled = busy;
  const artReady = drafts.size && size <= limit && !requiresUpdate;
  const titleReady = titleChanged() || modeChanged();
  $('upload').disabled = busy || !session || !(artReady || (titleReady && !drafts.size));
  const modeLocked = !!session && storedMode === null;
  for (const radio of document.querySelectorAll('input[name=titleMode]'))
    radio.disabled = busy || (modeLocked && radio.value === '1');
  $('titleModeHelp').hidden = draftMode() !== 1;
  $('titleLabel').innerHTML = draftMode() === 1 ? 'GT-1000이 연결되기 전에 표시할 글자' :
      '왼쪽 위 <b>MIDI</b> 대신 표시할 글자';
  $('title').disabled = busy || (!!session && !titleSupported);
  $('titleHelp').textContent = session && !titleSupported ?
      '이 펌웨어는 제목 변경을 지원하지 않아요. 펌웨어를 업데이트해 주세요.' :
      "영문(대문자로 표시), 숫자, 공백과 - / . : + % # ! ( ) _ = * ' , ? &, 최대 8자. 비우면 MIDI로 돌아가요.";
  $('remove').disabled = busy || !assets[selected];
  $('undo').disabled = busy || !drafts.has(selected);
  for (const id of ['file','scale','colors','frames']) $(id).disabled = busy;
  $('headerControl').hidden = selected !== 1;
  $('includeHeader').disabled = busy || format < 2;
  $('includeHeader').checked = preferHeader && format >= 2;
  $('colors').options[0].disabled = format < 2;
  $('frameControl').hidden = selected !== 0;
  $('fileHelp').textContent = selected === 0 ? 'PNG, JPEG, WebP 또는 GIF' : '정지 이미지 · PNG, JPEG, WebP';
  $('file').accept = selected === 0 ? 'image/png,image/jpeg,image/webp,image/gif' : 'image/png,image/jpeg,image/webp';
  $('usage').max = limit;
  $('usage').value = Math.min(limit,size);
  $('usage').classList.toggle('over', size > limit);
  $('total').textContent = bytesLabel(size) + ' / ' + bytesLabel(limit);
  $('remaining').textContent = size > limit ? bytesLabel(size-limit) + ' 초과 · 해상도, 색상 수 또는 프레임 수를 줄여 주세요.' : bytesLabel(limit-size) + ' 남음 · 목록 정보 24 B 포함';
  if (requiresUpdate) $('remaining').textContent += ' · 이 편집은 새 펌웨어가 필요해요.';
  [...$('slots').children].forEach((button, i) => {
    button.setAttribute('aria-pressed', i === selected);
    button.disabled = busy;
    const sizeLabel = assets[i] ? bytesLabel(assets[i].length) : '비어 있음';
    button.lastElementChild.textContent = i === 0 && headerFilled ?
        (assets[i] ? '숨김 · ' + sizeLabel : '숨김') : sizeLabel;
  });
}

function preview() {
  clearTimeout(timer);
  const assets = current();
  const decoded = assets.map((asset, i) => asset ? decodeAsset(asset, i) : null);
  const focused = decoded[selected];
  const source = files.get(selected);
  $('details').textContent = focused ? slots[selected].name + ' · ' + focused.width + ' × ' +
      focused.height + ' px · ' + focused.frames.length + '프레임 · ' +
      (source ? bytesLabel(source.size) + ' → ' : '') + bytesLabel(assets[selected].byteLength) : '';
  if (!lcdTemplate.naturalWidth) return;

  const canvas = $('preview');
  const ctx = canvas.getContext('2d');
  const row = Number($('previewMode').value) * previewStyle.length + Number(previewStyle.value);
  const sourceY = row * canvas.height;
  const [banner, background, ...cards] = decoded;
  const scratch = document.createElement('canvas');
  const pixels = scratch.getContext('2d');
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(lcdTemplate, 0, sourceY, canvas.width, canvas.height, 0, 0, canvas.width, canvas.height);

  // The template's right half captures the labels, borders and other pixels the
  // firmware draws over artwork. Draw those pixels only in regions with artwork.
  function paint(asset, frame, x, y, width, height, sourceX = 0, sourceTop = 0,
                 displayWidth = width, overlay = true) {
    scratch.width = asset.width;
    scratch.height = asset.height;
    pixels.putImageData(new ImageData(frame.pixels, asset.width, asset.height), 0, 0);
    const ratio = asset.width / displayWidth;
    ctx.drawImage(scratch, sourceX * ratio, sourceTop * ratio, width * ratio, height * ratio, x, y, width, height);
    if (overlay) ctx.drawImage(lcdTemplate, canvas.width + x, sourceY + y, width, height, x, y, width, height);
  }

  const {width: cardW, height: cardH} = slots[2];
  const {width: bannerW, height: headerH} = slots[0];
  if (background?.full) paint(background, background.frames[0], 0, 0, canvas.width, headerH);
  cards.forEach((card, i) => {
    const x = i * cardW;
    if (card) paint(card, card.frames[0], x, headerH, cardW, cardH);
    else if (background) paint(background, background.frames[0], x, headerH, cardW, cardH,
                               x, background.full ? headerH : 0, canvas.width);
  });

  const patchName = draftMode() === 1;
  if (banner && !background?.full && !patchName) {
    function showBanner(i) {
      const frame = banner.frames[i];
      paint(banner, frame, 104, 0, bannerW, headerH, 0, 0, bannerW, false);
      if (banner.frames.length > 1) {
        timer = setTimeout(() => showBanner((i + 1) % banner.frames.length), frame.ticks * 30);
      }
    }
    showBanner(0);
  }

  // Main-screen title, drawn like md400_lcd_draw_font_text (5x7 font, scale 2).
  // Firmware ink: black on a light top bar, white otherwise (luma of RGB565).
  // The template's label area is blank, so its top-left pixel is the bar colour.
  {
    const probe = document.createElement('canvas').getContext('2d');
    probe.drawImage(lcdTemplate, 2, sourceY + 2, 1, 1, 0, 0, 1, 1);
    const [r, g, b] = probe.getImageData(0, 0, 1, 1).data;
    ctx.fillStyle = (r >> 3) * 2 + (g >> 2) * 2 + (b >> 3) > 120 ? '#000' : '#fff';
    // Patch-name mode: the device's current name, or an example, in mixed case.
    const text = patchName ? (deviceName || samplePatchName).slice(0, patchNameMax) : draftTitle() || 'MIDI';
    [...text].forEach((ch, i) => {
      (font5x7Lower[ch] || font5x7[ch] || []).forEach((bits, row) => {
        for (let col = 0; col < 5; col++)
          if (bits & (16 >> col)) ctx.fillRect(8 + i * 12 + col * 2, 7 + row * 2, 2, 2);
      });
    });
  }
}

async function run(action) {
  if (busy) return;
  busy = true;
  controls();
  try { await action(); }
  catch (error) { status(error.message, true); }
  finally { busy = false; controls(); }
}

$('connect').addEventListener('click', () => run(async () => {
  if (!navigator.requestMIDIAccess || !isSecureContext)
    throw Error('Chrome 또는 Edge에서 HTTPS(또는 localhost) 주소로 열어 주세요.');
  session = null;
  format = latestFormat;
  status('Nexfoot USB MIDI 포트를 확인하는 중…');
  if (!midi) {
    midi = await navigator.requestMIDIAccess({sysex:true});
    midi.addEventListener('statechange', () => {
      if (session && [session.input,session.output].some(p => p.state === 'disconnected')) {
        session = null;
        format = latestFormat;
        controls();
        status('USB 연결이 끊겼어요. 다시 연결하면 편집을 이어갈 수 있어요.',true);
      }
    });
  }
  const isControl = p => /nexfoot|md400/i.test(p.name) && !/MIDI(?:IN|OUT)2/i.test(p.name) &&
                        p.state === 'connected';
  const inputs = [...midi.inputs.values()].filter(isControl);
  const outputs = [...midi.outputs.values()].filter(isControl);
  if (inputs.length !== 1 || outputs.length !== 1) throw Error('USB로 연결된 Nexfoot 한 대가 필요해요.');
  const candidate = new MidiSession(inputs[0], outputs[0]);
  const info = await candidate.request(commands.info);
  if (info.length !== 5 || info[0] < 1 || info[0] > latestFormat) throw Error('지원하지 않는 이미지 저장 형식이에요.');
  const newLimit = from14(info,1), size = from14(info,3);
  if (size > newLimit || newLimit > capacity || newLimit < 24) throw Error('기기 저장 공간 정보 오류');
  let assets = slots.map(() => null);
  if (size) {
    const buffer = new Uint8Array(size);
    for (let offset = 0; offset < size; offset += 24) {
      const count = Math.min(24,size-offset);
      status('저장된 이미지 읽는 중 · ' + Math.floor(offset*100/size) + '%');
      const data = await candidate.request(commands.read,[...u14(offset),count]);
      buffer.set(unpackMidi(data,count),offset);
    }
    assets = unpackBundle(buffer);
    assets.forEach((a,i) => { if (a) decodeAsset(a,i); });
  }
  stored = assets;
  format = info[0];
  try {
    const title = await candidate.request(commands.titleGet);
    storedTitle = String.fromCharCode(...title);
    titleSupported = true;
    if (!$('title').dataset.edited) $('title').value = storedTitle;
  } catch {
    storedTitle = null;
    titleSupported = false;
  }
  try {
    const reply = await candidate.request(commands.modeGet);
    storedMode = reply[0] ? 1 : 0;
    deviceName = reply[1] ? String.fromCharCode(...reply.slice(2)) : '';
    if (!$('title').dataset.modeEdited) setMode(storedMode);
  } catch {
    storedMode = null;
    deviceName = '';
    if (draftMode() === 1) setMode(0);
  }
  if (!drafts.has(1)) preferHeader = !!includesHeader(stored[1]);
  if (format < 2 && $('colors').value === '32') $('colors').value = '16';
  limit = newLimit;
  session = candidate;
  preview();
  status(format >= 2 ? '연결됐어요. 미리보기를 확인한 뒤 업로드해 주세요.' :
      '연결됐어요. 전체 높이 배경, 32색 또는 새 압축을 쓰려면 펌웨어를 업데이트해 주세요.');
}));

function crop(ctx, image, width, height) {
  const sw = image.displayWidth || image.width, sh = image.displayHeight || image.height;
  const zoom = Math.max(width/sw,height/sh), w = sw*zoom, h = sh*zoom;
  ctx.fillStyle = '#000';
  ctx.fillRect(0,0,width,height);
  ctx.drawImage(image,(width-w)/2,(height-h)/2,w,h);
  return ctx.getImageData(0,0,width,height).data;
}

async function convert(file) {
  const slot = selected, factor = +$('scale').value, colors = +$('colors').value;
  const heightPx = slot === 1 && preferHeader && format >= 2 ? fullHeight : slots[slot].height;
  const width = slots[slot].width / factor, height = heightPx / factor;
  if (!file.size || file.size > 20*1024*1024) throw Error('20MiB 이하의 이미지 파일을 선택해 주세요.');
  const canvas = document.createElement('canvas');
  canvas.width = width; canvas.height = height;
  const ctx = canvas.getContext('2d',{willReadFrequently:true});
  const frames = [];
  const gif = file.type === 'image/gif' || /\.gif$/i.test(file.name);
  if (gif) {
    if (slot !== 0) throw Error('GIF는 상단 배너에 넣을 수 있어요.');
    if (!('ImageDecoder' in globalThis)) throw Error('GIF를 변환할 수 있는 최신 크롬이 필요해요.');
    const decoder = new ImageDecoder({data: await file.arrayBuffer(),type:'image/gif'});
    try {
      await decoder.tracks.ready;
      await decoder.completed;
      const frameCount = decoder.tracks.selectedTrack.frameCount;
      const count = Math.min(frameCount,+$('frames').value);
      for (let i = 0; i < count; i++) {
        const frameIndex = Math.floor(i*frameCount/count);
        const {image} = await decoder.decode({frameIndex});
        try {
          const represented = Math.floor((i+1)*frameCount/count) - frameIndex;
          const ticks = Math.min(255, Math.max(1, Math.round((image.duration || 100000)*represented/30000)));
          frames.push({rgba:crop(ctx,image,width,height),ticks});
        } finally { image.close(); }
      }
    } finally { decoder.close(); }
  } else {
    const image = await createImageBitmap(file);
    try { frames.push({rgba:crop(ctx,image,width,height),ticks:1}); }
    finally { image.close(); }
  }
  drafts.set(slot,encodeAsset(width,height,frames,colors,format));
  files.set(slot,file);
  preview();
  status('변환됐어요. 저장 공간과 미리보기를 확인해 주세요.');
}

$('file').addEventListener('change', () => {
  const file = $('file').files[0];
  $('file').value = '';
  if (file) run(() => convert(file));
});
const drop = $('drop');
for (const type of ['dragenter', 'dragover']) drop.addEventListener(type, event => {
  event.preventDefault();
  if (!busy) drop.classList.add('over');
});
for (const type of ['dragleave', 'drop']) drop.addEventListener(type, () => drop.classList.remove('over'));
drop.addEventListener('drop', event => {
  event.preventDefault();
  const file = event.dataTransfer?.files?.[0];
  if (file && !busy) run(() => convert(file));
});
$('secureNotice').hidden = !!navigator.requestMIDIAccess && isSecureContext;
for (const key of ['scale','colors','frames']) $(key).addEventListener('change', () => {
  const file = files.get(selected);
  if (file) run(() => convert(file));
});
$('includeHeader').addEventListener('change', event => {
  preferHeader = event.target.checked;
  const file = files.get(1);
  if (file) run(async () => {
    try { await convert(file); }
    catch (error) { preferHeader = !!includesHeader(current()[1]); throw error; }
  });
  else if (current()[1]) status('적용하려면 메인 배경 원본 이미지를 다시 선택해 주세요.');
});
$('remove').addEventListener('click', () => {
  drafts.set(selected,null);
  files.delete(selected);
  preview();
  controls();
  status('업로드하면 이 위치의 이미지가 지워져요.');
});
$('undo').addEventListener('click', () => {
  drafts.delete(selected);
  files.delete(selected);
  if (selected === 1) preferHeader = !!includesHeader(stored[1]);
  preview();
  controls();
  status('이 위치의 변경을 취소했어요.');
});
async function uploadTitle(device) {
  const title = draftTitle();
  status('메인 화면 제목 저장 중…');
  await device.request(commands.titleSet, [...title].map(c => c.charCodeAt(0)), 4000);
  storedTitle = title;
  $('title').value = title;
}

async function uploadMode(device) {
  const mode = draftMode();
  status('제목 종류 저장 중…');
  await device.request(commands.modeSet, [mode], 4000);
  storedMode = mode;
  if (!mode) deviceName = '';
}

$('upload').addEventListener('click', () => run(async () => {
  const device = session, assets = current(), data = bundle(assets);
  if (!device) return;
  if (!drafts.size) {
    if (!titleChanged() && !modeChanged()) return;
    if (titleChanged()) await uploadTitle(device);
    if (modeChanged()) await uploadMode(device);
    status(storedMode === 1 ? '업로드 완료 · GT-1000이 연결되면 패치 이름이 표시돼요.' :
        '업로드 완료 · 메인 화면 제목이 바뀌었어요.');
    return;
  }
  if (data.length > limit) return;
  status('이미지 저장을 준비하는 중…');
  await device.request(commands.begin,u14(data.length),6000);
  for (let offset = 0; offset < data.length; offset += 42) {
    status('업로드 중 · ' + Math.floor(offset*100/data.length) + '%');
    await device.request(commands.write,[...u14(offset),...packMidi(data.subarray(offset,offset+42))]);
  }
  status('플래시에서 읽어 다시 검증하는 중…');
  await device.request(commands.commit,hash(data),6000);
  stored = assets;
  drafts.clear();
  if (titleChanged()) await uploadTitle(device);
  if (modeChanged()) await uploadMode(device);
  status('업로드 완료 · 첫 MIDI 화면에 적용됐어요.');
}));

slots.forEach(({name}, i) => {
  const button = document.createElement('button');
  button.type = 'button';
  const info = document.createElement('small');
  button.append(name,info);
  button.addEventListener('click', () => { selected = i; preview(); controls(); });
  $('slots').append(button);
});
controls();
$('previewMode').addEventListener('change', preview);
previewStyle.addEventListener('change', preview);
$('title').addEventListener('input', () => {
  $('title').dataset.edited = '1';
  preview();
  controls();
});
$('title').addEventListener('change', () => { $('title').value = draftTitle(); });
for (const radio of document.querySelectorAll('input[name=titleMode]')) radio.addEventListener('change', () => {
  $('title').dataset.modeEdited = '1';
  preview();
  controls();
});
lcdTemplate.addEventListener('load', preview);
lcdTemplate.addEventListener('error', () => {
  $('preview').hidden = true;
  $('previewError').hidden = false;
});
lcdTemplate.src = new URL('./lcd-template.png?layout=untinted-header', import.meta.url);
