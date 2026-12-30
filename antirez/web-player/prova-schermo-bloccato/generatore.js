// Worker: nel player vero qui staranno rete, demuxer e decoder.
// Genera i campioni quando l'uscita li chiede e intanto prova timer e rete.
const NOTE = [261.63, 329.63, 392, 440, 523.25, 440, 392, 329.63];
let frequenza = 48000;
let n = 0; // campioni generati finora

export function campione(i, sr) {
  const nota = NOTE[Math.floor(i / sr) % NOTE.length];
  const t = (i % sr) / sr; // 0..1 dentro il secondo
  const inviluppo = Math.min(1, t * 50, (1 - t) * 5); // evita i clic
  return 0.2 * inviluppo * Math.sin(2 * Math.PI * nota * t);
}

function genera(quanti, porta) {
  const pezzo = Math.round(frequenza / 2);
  while (quanti > 0) {
    const pcm = new Float32Array(Math.min(quanti, pezzo));
    for (let i = 0; i < pcm.length; i++) pcm[i] = campione(n++, frequenza);
    quanti -= pcm.length;
    porta.postMessage(pcm, [pcm.buffer]); // spostato, non copiato
  }
}

async function provaRete() {
  let ok = false;
  try {
    const r = await fetch(`ping.txt?${Date.now()}`, { cache: 'no-store' });
    await r.text();
    ok = r.ok;
  } catch { /* resta false */ }
  postMessage({ tipo: 'rete', t: Date.now(), ok });
}

self.onmessage = ({ data }) => {
  if (data.porta) {
    frequenza = data.frequenza;
    data.porta.onmessage = (e) => genera(e.data, data.porta);
  }
  let giro = 0;
  setInterval(() => {
    postMessage({ tipo: 'timer', t: Date.now() });
    if (giro++ % 5 === 0) provaRete();
  }, 1000);
};
