// Fake waveforms / MIDI for the mockups.
function rnd(seed){let s=seed;return()=>{s=(s*16807)%2147483647;return s/2147483647}}
document.querySelectorAll('[data-wave]').forEach((el,k)=>{
  const c=document.createElement('canvas');const w=el.clientWidth,h=el.clientHeight;c.width=w;c.height=h;el.appendChild(c);
  const g=c.getContext('2d');const col=el.dataset.wave;const r=rnd(k*977+13);
  const kind=el.dataset.kind||'audio';const end=+(el.dataset.end||0.92)*w;const start=+(el.dataset.start||0.02)*w;
  if(kind==='midi'){
    const rows=+(el.dataset.rows||6);const rh=(h-8)/rows;
    for(let i=0;i<rows;i++){g.fillStyle='rgba(255,255,255,.04)';g.fillRect(0,4+i*rh+rh-1,w,1)}
    for(let x=start;x<end;x+=3+r()*7){const i=Math.floor(r()*rows);if(r()<(i>rows-3?.9:.35)){g.fillStyle=col;g.globalAlpha=.45+r()*.55;g.fillRect(x,4+i*rh+1,2.2,rh-2)}}
    return;
  }
  if(kind==='roll'){
    let p=h/2;for(let x=start;x<end;){const len=6+r()*26;p+= (r()-.5)*14;p=Math.max(6,Math.min(h-10,p));g.fillStyle=col;g.globalAlpha=.6+r()*.4;g.fillRect(x,p,len-2,4);x+=len}
    return;
  }
  const mid=h/2;let env=0.4;g.fillStyle=col;g.globalAlpha=.9;
  for(let x=0;x<w;x++){
    if(x<start||x>end){g.fillRect(x,mid,1,1);continue}
    env+= (r()-.5)*.08;env=Math.max(.15,Math.min(.95,env));
    const sparse=+(el.dataset.sparse||0);if(sparse&&r()<sparse){g.fillRect(x,mid,1,1);continue}
    const a=env*(0.35+r()*.65)*mid*.92;g.fillRect(x,mid-a,1,a*2);
  }
});
