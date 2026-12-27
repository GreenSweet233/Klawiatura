// The editor compiles geometry. Selection and placement happen at play time.
const RandomLevel = (() => {
  const types = ['actors', 'backdrops', 'collisions'];
  const safeActors = new Set([17, 20, 24, 27, 30, 37, 39, 41, 42, 63, 74, 84]);
  function floor(width) {
    const cells = [], backdrops = [];
    for (let x = 0; x < width; x += 32) {
      for (let row = 0; row < 2; row++) {
        cells.push([x / 32, 13 + row, 1]);
        backdrops.push({sprite:'tiles/grass/' + (row ? 4 : 1), pos:[x,416 + 32*row,20]});
      }
    }
    return {width, actors:[], backdrops, collisions:[
      {pos:[0,0], size:[width/32,15], cell_size:[32,32], cells}
    ]};
  }

  // A conservative top-screen profile. Reject cut pipes, tall steps, long
  // holes and scripts whose targets would be in a different level.
  function prepare(c) {
    const {width, data} = c;
    if (!Number.isInteger(width) || width < 192 || width > 2048 || width % 32 ||
        data.collisions.length > 20) return;
    const top = Array(width/32).fill(480);
    for (const g of data.collisions) {
      const [cw,ch] = g.cell_size;
      for (const [cx,cy,f] of g.cells) {
        const x = g.pos[0]+cx*cw, y = g.pos[1]+cy*ch;
        if (f !== 1 || x < 0 || x+cw > width || x%32 || cw%32 || y < 0) return;
        for (let i=x/32; i<(x+cw)/32; ++i) top[i] = Math.min(top[i], y);
      }
    }
    // Item and brick blocks live in the actor list. Treat low ceilings
    // and stacked blocks as solid steps even without a collision cell.
    const blocks = data.actors.filter(a=>a.id===24 && !a.multiplayer)
      .sort((a,b)=>b.pos[1]-a.pos[1]);
    for (const {pos:[x,y]} of blocks) {
      if (x%32 || x<0 || x>=width) return;
      const i=x/32;
      if (top[i]===480 && y>=320) return;
      if (y<top[i] && top[i]-y<96) top[i]=y;
    }
    if ([...top.slice(0,2), ...top.slice(-2)].some(y => y !== 416)) return;
    let last = 416, hole = 0;
    for (const y of top) {
      if (y === 480) { if (++hole > 3) return; continue; }
      if (Math.abs(y-last) > (hole ? 32 : 96)) return;
      last = y;
      hole = 0;
    }
    const actors = data.actors.filter(a => safeActors.has(a.id) && !a.multiplayer &&
      a.pos[1] >= 0 && a.pos[1] < 480 && a.pos[0] >= 0 && a.pos[0] < width)
      .sort((a,b) => a.pos[0]-b.pos[0]);
    // Reserve both sides of every join. Moving enemies can still enter
    // later, but none may start on the seam.
    if (actors.some(a=>[37,39,41,63,74,84].includes(a.id) &&
        (a.pos[0]<32 || a.pos[0]>=width-32))) return;
    if (actors.length > 100 || (top.every(y=>y===416) && !actors.some(a=>a.id!==17))) return;
    const layers = c.data.backdrops.filter(b=>b.pos[2]>=190 && b.pos[1]<480 && b.size)
      .map(b=>({...b,pos:[0,...b.pos.slice(1)],size:[640,b.size[1]]}))
      .sort((a,b)=>b.pos[2]-a.pos[2]);
    const backdrops = data.backdrops.filter(b => b.pos[1] < 480 && b.pos[2] < 190 &&
      !b.sprite?.startsWith('markers/goal'));
    const margin = n => c.extra_policy === 'blank_only' ? 0 :
      Math.floor(Math.min(640, c.extra_width_max ?? 640, Math.max(0,n || 0))/32);
    return {id:c.id, source:c.source, layers, width, weight:Math.min(10000, Math.max(1, Math.trunc(c.weight || 1))),
      left:margin(c.extra_width_left), right:margin(c.extra_width_right),
      actors, backdrops, collisions:data.collisions};
  }

  // Some initial 640 px cuts divide a pipe. Search inward on the tile
  // grid, retaining the widest safe interior with at least 384 px.
  function candidate(c) {
    if (!c.allowed || c.role !== 'middle' || c.height !== 480 || c.excluded_regions?.length ||
        !c.data?.collisions?.length || c.data.actors.some(a=>[11,12,13,14,15].includes(a.id))) return;
    const whole = prepare(c);
    if (whole) return whole;
    if (c.width !== 640) return;
    const shift = (obj,x) => ({...obj,pos:[obj.pos[0]-x,...obj.pos.slice(1)]});
    for (let width=608; width>=384; width-=32) {
      for (let l=0; l+width<=640; l+=32) {
        const r=l+width;
        const inside = a => a.pos[0]>=l && a.pos[0]<r;
        const data = {
          actors:c.data.actors.filter(inside).map(a=>shift(a,l)),
          backdrops:c.data.backdrops.filter(b=>b.pos[2]>=190 || inside(b)).map(b=>shift(b,l)),
          collisions:[],
        };
        for (const g of c.data.collisions) {
          const cells = g.cells.filter(([cx])=>{
            const x=g.pos[0]+cx*g.cell_size[0];
            return x<r && x+g.cell_size[0]>l;
          });
          if (cells.length) data.collisions.push({...shift(g,l),cells});
        }
        const part = prepare({...c, data, width});
        if (part) return {...part,trimLeft:l};
      }
    }
  }

  function compile(lib) {
    const skip = new Set(lib.excluded_sources);
    const pool = lib.chunks.filter(c => !skip.has(c.source) && !/(^|[\\/])8_/i.test(c.source))
      .map(candidate).filter(Boolean).sort((a,b) => a.id < b.id ? -1 : a.id > b.id ? 1 : 0);
    if (!pool.length || pool.length > 4096) throw Error('需要 1–4096 个符合接缝要求的中段');
    if (pool.some((c,i) => !c.id || c.id === pool[i-1]?.id)) throw Error('地形块 ID 为空或重复');
    const start = floor(320), end = floor(640);
    start.actors.push({id:1,pos:[84,415]});
    end.actors.push({id:10,pos:[65,384],scale:[524288,65536]}, {id:9,pos:[235,143]},
      {id:10,pos:[321,384],scale:[524288,65536]});
    end.backdrops.push({sprite:'markers/goal',pos:[192,128,23]},
      {sprite:'markers/goal/mark',pos:[32,384,23]});
    return {version:2, start, end, spacer:floor(32), pool};
  }

  function rng(seed) {
    let h = 0x811c9dc5;
    for (const b of new TextEncoder().encode(seed || 'default')) h = Math.imul(h^b,0x01000193);
    const hash = h >>> 0;
    const s = Array.from({length:4}, () => {
      let z = h = (h+0x9e3779b9)>>>0;
      z = Math.imul(z^(z>>>16),0x85ebca6b);
      z = Math.imul(z^(z>>>13),0xc2b2ae35);
      return z^(z>>>16);
    });
    const rot = (x,k) => (x<<k)|(x>>>(32-k));
    function next() {
      const result = Math.imul(rot(Math.imul(s[1],5),7),9)>>>0, t=s[1]<<9;
      s[2]^=s[0]; s[3]^=s[1]; s[1]^=s[2]; s[0]^=s[3]; s[2]^=t; s[3]=rot(s[3],11);
      return result;
    }
    function below(n) {
      let p;
      do { p = BigInt(next()) * BigInt(n); } while (Number(p & 0xffffffffn) < 0x100000000%n);
      return Number(p >> 32n);
    }
    return {hash,next,below};
  }

  function generate(lib, seed, width=0) {
    if (width!==0 && (!Number.isInteger(width) || width<1600 || width>12800))
      throw Error('总宽度应为 1600–12800 的整数，或选自动');
    const {below,hash} = rng(seed), pool = lib.pool.slice();
    const n = width ? pool.length : Math.min(pool.length,3+below(3));
    const level = {label:'@RND', tracks:[{track:'smw/overworld'}], actors:[], collisions:[],
      backdrops:[], regions:[], segments:[], seed:seed || 'default', seed32:hash};
    let x = 0, right = 0;
    function append(c) {
      for (const key of types) for (const item of c[key])
        level[key].push({...item,pos:[item.pos[0]+x,...item.pos.slice(1)]});
      x += c.width;
    }
    append(lib.start);
    for (let i=0;i<n;++i) {
      const budget = width ? Math.ceil(width/32)*32 - lib.end.width - x : Infinity;
      const fits = pool.filter(c=>c.width<=budget);
      if (!fits.length) break;
      // Prefer exact fits, then leave enough room for another segment.
      const exact = fits.filter(c=>c.width===budget);
      const roomy = fits.filter(c=>budget-c.width>=384);
      const choices = exact.length ? exact : roomy.length ? roomy : fits;
      let r = below(choices.reduce((sum,c)=>sum+c.weight,0));
      const c = choices.find(c=>(r-=c.weight)<0);
      pool.splice(pool.indexOf(c),1);
      const cap = Math.min(right,c.left,(budget-c.width)/32);
      if (cap) for (let j=below(cap+1);j>0;--j) append(lib.spacer);
      level.regions.push({x,width:c.width,source:c.source,layers:c.layers});
      level.segments.push(c.id);
      append(c);
      right = c.right;
    }
    if (!level.segments.length) throw Error('没有可用于该宽度的地形块');
    if (width && width-lib.end.width-x>2048) throw Error('候选不足，请缩短关卡或增加可用块');
    while (width && x+lib.end.width<width) append(lib.spacer);
    append(lib.end);
    if (width) x=width;
    if (level.collisions.length>255 || level.actors.length>800 || level.backdrops.length>8000)
      throw Error('超出引擎容量，请缩短关卡');
    level.size = [x,480];
    level.bounds = [0,0,x,480];
    level.time = Math.max(180,Math.min(600,Math.round(x/20)));

    return level;
  }
  return {compile,generate,rng,candidate};
})();

if (typeof module !== 'undefined') {
  module.exports = RandomLevel;
  if (require.main === module) {
    const lib = RandomLevel.compile(require('./chunks.json'));
    require('node:fs').writeFileSync(__dirname+'/../../assets/data/MarioForever/random/library.json',
      JSON.stringify(lib)+'\n');
    console.log(lib.pool.length, 'eligible chunks');
  }
}
