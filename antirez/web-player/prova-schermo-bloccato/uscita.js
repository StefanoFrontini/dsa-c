// AudioWorklet: suona i campioni ricevuti e misura le interruzioni.
const SCORTA_S = 10; // secondi di audio da tenere pronti

class Uscita extends AudioWorkletProcessor {
  constructor() {
    super();
    this.coda = [];
    this.pos = 0;
    this.pronti = 0;   // campioni in coda
    this.inArrivo = 0; // campioni chiesti e non ancora arrivati
    this.suonati = 0;
    this.vuoti = 0;    // campioni di silenzio per mancanza di dati
    this.ultimo = 0;
    this.bucoMax = 0;  // pausa più lunga tra due chiamate, in ms
    this.prossimo = 0;
    this.port.onmessage = ({ data }) => {
      this.porta = data.porta;
      this.porta.onmessage = ({ data: pcm }) => {
        this.coda.push(pcm);
        this.pronti += pcm.length;
        this.inArrivo -= pcm.length;
      };
    };
  }

  process(_ingressi, uscite) {
    const ora = Date.now();
    if (this.ultimo) this.bucoMax = Math.max(this.bucoMax, ora - this.ultimo);
    this.ultimo = ora;

    const canali = uscite[0];
    const primo = canali[0];
    for (let i = 0; i < primo.length; i++) {
      if (this.coda.length === 0) {
        primo[i] = 0;
        if (this.suonati > 0) this.vuoti++;
        continue;
      }
      primo[i] = this.coda[0][this.pos++];
      this.pronti--;
      this.suonati++;
      if (this.pos === this.coda[0].length) {
        this.coda.shift();
        this.pos = 0;
      }
    }
    for (let c = 1; c < canali.length; c++) canali[c].set(primo);

    const mancano = SCORTA_S * sampleRate - this.pronti - this.inArrivo;
    if (this.porta && mancano >= sampleRate / 2) {
      this.inArrivo += mancano;
      this.porta.postMessage(mancano);
    }
    if (currentFrame >= this.prossimo) {
      this.prossimo = currentFrame + sampleRate / 2;
      this.port.postMessage({
        t: ora,
        suonati: this.suonati / sampleRate,
        vuoti: this.vuoti / sampleRate,
        bucoMax: this.bucoMax,
      });
      this.bucoMax = 0;
    }
    return true;
  }
}
registerProcessor('uscita', Uscita);
