const $ = (id) => document.getElementById(id);
const NOMI = { diretta: 'A. AudioWorklet diretto', elemento: 'B. Dentro un elemento audio', file: 'C. File normale' };
const CHIAVE = 'prova-schermo-bloccato';

const salvati = leggi();
let prova = null; // la prova in corso

function leggi() {
  try { return JSON.parse(localStorage.getItem(CHIAVE)) ?? { risultati: [], eventi: [] }; }
  catch { return { risultati: [], eventi: [] }; }
}
function salva() {
  try { localStorage.setItem(CHIAVE, JSON.stringify(salvati)); } catch { /* memoria piena o negata */ }
}

let ultimoAnnuncio = '';
function annuncia(testo) {
  if (testo === ultimoAnnuncio) testo += '\u00A0'; // VoiceOver salta i messaggi identici
  ultimoAnnuncio = testo;
  $('stato').textContent = testo;
}
function evento(testo) {
  salvati.eventi.push(`${new Date().toLocaleTimeString('it-IT')}  ${testo}`);
  salvati.eventi = salvati.eventi.slice(-80);
  salva();
  $('eventi').textContent = salvati.eventi.join('\n');
}

const installata = matchMedia('(display-mode: standalone)').matches || navigator.standalone === true;
const sessione = 'audioSession' in navigator;

// ---------- avvio e arresto ----------

function fileWav(secondi, sr, campione) {
  const n = secondi * sr;
  const b = new ArrayBuffer(44 + n * 2);
  const v = new DataView(b);
  const testo = (o, s) => [...s].forEach((c, i) => v.setUint8(o + i, c.charCodeAt(0)));
  testo(0, 'RIFF'); v.setUint32(4, 36 + n * 2, true); testo(8, 'WAVEfmt ');
  v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
  v.setUint32(24, sr, true); v.setUint32(28, sr * 2, true);
  v.setUint16(32, 2, true); v.setUint16(34, 16, true);
  testo(36, 'data'); v.setUint32(40, n * 2, true);
  for (let i = 0; i < n; i++) v.setInt16(44 + i * 2, campione(i, sr) * 32767, true);
  return new Blob([b], { type: 'audio/wav' });
}

function tono(i, sr) { // come nel worker, qui serve solo per il file
  const note = [261.63, 329.63, 392, 440, 523.25, 440, 392, 329.63];
  const t = (i % sr) / sr;
  return 0.2 * Math.min(1, t * 50, (1 - t) * 5) * Math.sin(2 * Math.PI * note[Math.floor(i / sr) % 8] * t);
}

async function avvia(modo) {
  const p = { modo, audio: [], timer: [], rete: [], nascostaDa: 0, ctx: null, elemento: null, url: null };
  prova = p;
  // Senza "playback" iOS ferma Web Audio quando la pagina va in background.
  if (sessione) navigator.audioSession.type = 'playback';

  p.worker = new Worker('generatore.js', { type: 'module' });
  p.worker.onmessage = ({ data }) => p[data.tipo].push(data);
  p.worker.onerror = (e) => evento(`errore nel worker: ${e.message}`);

  if (modo === 'file') {
    p.elemento = new Audio();
    p.url = URL.createObjectURL(fileWav(600, 8000, tono));
    p.elemento.src = p.url;
    p.elemento.loop = true;
    ascolta(p.elemento);
    p.worker.postMessage({});
    await p.elemento.play();
    p.campiona = setInterval(() => misuraFile(p), 500);
  } else {
    // Contesto, resume() e play() partono subito, dentro il tocco dell'utente.
    p.ctx = new AudioContext();
    p.ctx.onstatechange = () => evento(`contesto audio: ${p.ctx.state}`);
    const ripresa = p.ctx.resume();
    let destinazione = p.ctx.destination;
    let play;
    if (modo === 'elemento') {
      destinazione = p.ctx.createMediaStreamDestination();
      p.elemento = new Audio();
      p.elemento.srcObject = destinazione.stream;
      ascolta(p.elemento);
      play = p.elemento.play();
    }
    await p.ctx.audioWorklet.addModule('uscita.js');
    const nodo = new AudioWorkletNode(p.ctx, 'uscita', { numberOfInputs: 0, outputChannelCount: [2] });
    nodo.port.onmessage = ({ data }) => p.audio.push(data);
    nodo.connect(destinazione);
    const { port1, port2 } = new MessageChannel();
    nodo.port.postMessage({ porta: port1 }, [port1]);
    p.worker.postMessage({ porta: port2, frequenza: p.ctx.sampleRate }, [port2]);
    await Promise.all([ripresa, play]);
  }
  comandiDiSistema(p);
}

function ascolta(elemento) {
  for (const nome of ['pause', 'playing', 'stalled', 'ended', 'error']) {
    elemento.addEventListener(nome, () => evento(`elemento audio: ${nome}`));
  }
}

function comandiDiSistema(p) {
  if (!('mediaSession' in navigator)) return;
  navigator.mediaSession.metadata = new MediaMetadata({ title: 'Prova a schermo bloccato', artist: NOMI[p.modo] });
  navigator.mediaSession.playbackState = 'playing';
  const imposta = (azione, fn) => navigator.mediaSession.setActionHandler(azione, fn);
  imposta('pause', () => {
    evento('comando di sistema: pausa');
    p.elemento?.pause();
    p.ctx?.suspend();
    navigator.mediaSession.playbackState = 'paused';
  });
  imposta('play', async () => {
    evento('comando di sistema: play');
    try {
      await Promise.all([p.ctx?.resume(), p.elemento?.play()]);
      navigator.mediaSession.playbackState = 'playing';
    } catch (e) { evento(`ripresa fallita: ${e.message}`); }
  });
}

function ferma() {
  const p = prova;
  prova = null;
  if (!p) return;
  clearInterval(p.campiona);
  p.worker.terminate();
  p.elemento?.pause();
  if (p.ctx) { p.ctx.onstatechange = null; p.ctx.close(); }
  if (p.url) URL.revokeObjectURL(p.url);
  if ('mediaSession' in navigator) navigator.mediaSession.playbackState = 'none';
}

// ---------- misure ----------

function misuraFile(p) {
  p.audio.push({ t: Date.now(), suonati: p.elemento.currentTime, vuoti: 0, bucoMax: 0 });
}

function bucoPiuLungo(voci, da, a) {
  const tempi = [da, ...voci.map((v) => v.t).filter((t) => t > da && t < a), a];
  return Math.max(...tempi.slice(1).map((t, i) => t - tempi[i])) / 1000;
}

function calcola(p, da, a) {
  const durata = (a - da) / 1000;
  const prima = p.audio.findLast((v) => v.t <= da);
  // Se dopo lo sblocco non arriva più niente, l'audio è ancora fermo: il tempo
  // va contato fino ad adesso, non fino all'ultima misura ricevuta.
  const ripreso = p.audio.find((v) => v.t >= a);
  const dopo = ripreso ?? p.audio.at(-1);
  const fine = ripreso?.t ?? a;
  const buchi = p.audio.filter((v) => v.t > da && v.t <= fine).map((v) => v.bucoMax);
  if (!ripreso && dopo) buchi.push(a - dopo.t);
  const suonati = prima && dopo ? Math.max(0, dopo.suonati - prima.suonati) : 0;
  const tempo = prima ? (fine - prima.t) / 1000 : durata;
  const quota = tempo > 0 ? Math.min(1, suonati / tempo) : 0;
  const rete = p.rete.filter((v) => v.t > da && v.t < a);
  return {
    quando: new Date(da).toLocaleString('it-IT'),
    modo: p.modo,
    installata,
    durata: Math.round(durata),
    quota: Math.round(quota * 100),
    vuoti: prima && dopo ? +(dopo.vuoti - prima.vuoti).toFixed(1) : null,
    bucoAudio: p.modo === 'file' ? null : +(Math.max(0, ...buchi) / 1000).toFixed(1),
    bucoWorker: +bucoPiuLungo(p.timer, da, a).toFixed(1),
    reteOk: rete.filter((v) => v.ok).length,
    reteErrori: rete.filter((v) => !v.ok).length,
  };
}

function verdetto(r) {
  if (r.quota >= 98) return 'Audio continuo';
  if (r.quota >= 50) return 'Audio a tratti';
  return 'Audio fermato';
}

document.addEventListener('visibilitychange', async () => {
  const p = prova;
  if (!p) return;
  if (document.hidden) {
    p.nascostaDa = Date.now();
    if (p.modo === 'file') misuraFile(p);
    evento('pagina nascosta');
    return;
  }
  const da = p.nascostaDa, a = Date.now();
  if (p.modo === 'file') misuraFile(p);
  evento(`pagina visibile dopo ${Math.round((a - da) / 1000)} s`);
  if (!da) return;
  await new Promise((r) => setTimeout(r, 1500)); // arrivano i messaggi rimasti in coda
  const r = calcola(p, da, a);
  salvati.risultati.push(r);
  salva();
  mostra();
  annuncia(`${verdetto(r)}: ${r.quota}% in ${r.durata} secondi.`);
  if (p === prova && p.ctx && p.ctx.state !== 'running') {
    p.ctx.resume().catch((e) => evento(`ripresa fallita: ${e.message}`));
  }
});

// ---------- interfaccia ----------

function righe(r) {
  return [
    ['Aperta come', r.installata ? 'app installata' : 'pagina del browser'],
    ['Schermo nascosto per', `${r.durata} s`],
    ['Audio riprodotto', `${r.quota}%`],
    ['Silenzio per mancanza di dati', r.vuoti === null ? 'non misurato' : `${r.vuoti} s`],
    ['Pausa più lunga dell’audio', r.bucoAudio === null ? 'non misurata' : `${r.bucoAudio} s`],
    ['Pausa più lunga del worker', `${r.bucoWorker} s`],
    ['Richieste di rete riuscite', `${r.reteOk} di ${r.reteOk + r.reteErrori}`],
  ];
}

function mostra() {
  $('nessuno').hidden = salvati.risultati.length > 0;
  $('risultati').replaceChildren(...salvati.risultati.map((r) => {
    const li = document.createElement('li');
    const h3 = document.createElement('h3');
    h3.textContent = `${NOMI[r.modo]}: ${verdetto(r)}`;
    const dl = document.createElement('dl');
    for (const [nome, valore] of righe(r)) {
      const dt = document.createElement('dt'); dt.textContent = nome;
      const dd = document.createElement('dd'); dd.textContent = valore;
      dl.append(dt, dd);
    }
    li.append(h3, dl);
    return li;
  }));
}

function rapporto() {
  return [
    navigator.userAgent,
    `audioSession: ${sessione ? 'sì' : 'no'} - installata: ${installata ? 'sì' : 'no'}`,
    ...salvati.risultati.map((r) => `\n[${r.quando}] ${NOMI[r.modo]}: ${verdetto(r)}\n`
      + righe(r).map(([n, v]) => `  ${n}: ${v}`).join('\n')),
    '\nEventi', ...salvati.eventi,
  ].join('\n');
}

$('comando').addEventListener('click', async () => {
  if (prova) {
    ferma();
    evento('fermato');
    $('comando').textContent = 'Avvia';
    annuncia('Fermato.');
    return;
  }
  const modo = document.querySelector('input[name="modo"]:checked').value;
  $('comando').textContent = 'Ferma';
  try {
    await avvia(modo);
    evento(`avviato: ${NOMI[modo]}`);
    annuncia('In riproduzione. Ora blocca il telefono.');
  } catch (e) {
    ferma();
    $('comando').textContent = 'Avvia';
    evento(`avvio fallito: ${e.name}: ${e.message}`);
    annuncia(`Avvio fallito: ${e.message}`);
  }
});

for (const radio of document.querySelectorAll('input[name="modo"]')) {
  radio.addEventListener('change', () => {
    if (!prova) return;
    ferma();
    evento('fermato: cambiata uscita');
    $('comando').textContent = 'Avvia';
    annuncia('Fermato. Tocca Avvia per provare la nuova uscita.');
  });
}

$('copia').addEventListener('click', async () => {
  try {
    await navigator.clipboard.writeText(rapporto());
    annuncia('Rapporto copiato.');
  } catch { annuncia('Copia non riuscita.'); }
});

$('cancella').addEventListener('click', () => {
  salvati.risultati = [];
  salvati.eventi = [];
  salva();
  mostra();
  $('eventi').textContent = '';
  annuncia('Risultati cancellati.');
});

mostra();
evento(`pagina aperta (${installata ? 'app installata' : 'browser'}, audioSession ${sessione ? 'sì' : 'no'})`);
