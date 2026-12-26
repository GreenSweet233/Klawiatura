// Resolve engine sprite names to atlas frames. Plain PNGs need no metadata.
function textureRenderer(redraw) {
  const sprites = new Map(), images = new Map(), files = new Map();
  let frame;
  const root = '../../assets/data/MarioForever/textures/';
  function refresh() {
    cancelAnimationFrame(frame);
    frame = requestAnimationFrame(redraw);
  }
  function image(name) {
    if (!images.has(name)) {
      const img = new Image(), file = files.get(name+'.png');
      const base = name.endsWith('/minix') ? '../../assets/data/MarioMinix/textures/' : root;
      img.src = file ? URL.createObjectURL(file) : base+name+'.png';
      images.set(name, img.decode().then(()=>img).finally(()=>{
        if (file) URL.revokeObjectURL(img.src);
      }));
    }
    return images.get(name);
  }
  async function load(name) {
    const path = name+'.json', file = files.get(path);
    let meta = {};
    if (file) meta = JSON.parse(await file.text());
    else if (!files.size) {
      const res = await fetch(root+path);
      if (res.ok) meta = await res.json();
    }
    const img = await image(meta.texture || name);
    const [x,y,r,b] = meta.uvs || [0,0,img.width,img.height];
    const [w,h] = meta.size || [r-x,b-y];
    return {img,x,y,sw:r-x,sh:b-y,w,h,offset:meta.offset || [0,0]};
  }
  function paint(ctx, name, obj) {
    if (!name || !/^[\w /.-]+$/.test(name) || name.includes('..')) return false;
    if (!sprites.has(name)) {
      sprites.set(name,null);
      load(name).then(s=>{ sprites.set(name,s); refresh(); }).catch(()=>{});
    }
    const s = sprites.get(name);
    if (!s) return false;
    const [w,h] = obj.size || [s.w,s.h];
    const [fx,fy] = obj.flip || [];
    ctx.save();
    ctx.translate(obj.pos[0]-s.offset[0]+(fx?w:0),obj.pos[1]-s.offset[1]+(fy?h:0));
    ctx.scale(fx?-1:1,fy?-1:1);
    ctx.drawImage(s.img,s.x,s.y,s.sw,s.sh,0,0,w,h);
    ctx.restore();
    return true;
  }
  function directory(list) {
    files.clear(); images.clear(); sprites.clear();
    for (const f of list) files.set(f.webkitRelativePath.split('/').slice(1).join('/'),f);
    refresh();
  }
  return {paint,directory};
}
