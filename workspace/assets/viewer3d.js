/* The referee replay supplies all geometry, actor positions, and effect timing. */
(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const PALETTE = ['#10b981', '#3b82f6', '#ef4444', '#f59e0b', '#a855f7', '#0ea5e9', '#e879f9', '#65a30d'];
  const PLAYER_ART = [
    [/gpt.*sol|^sol$/i, 'GPT Sol', 'sol', 'gpt-sol'],
    [/gpt.*astra|^astra$/i, 'GPT Astra', 'astra', 'gpt-astra'],
    [/claude.*sonnet|^sonnet/i, 'Claude Sonnet', 'opus', 'claude'],
    [/claude.*opus|^opus/i, 'Claude Opus', 'opus', 'claude'],
    [/gemini.*neon/i, 'Gemini Neon', 'gemini_s', 'gemini-small'],
    [/gemini/i, 'Gemini', 'gemini', 'gemini'],
    [/minimax/i, 'MiniMax 4', 'minimax4', 'minimax'],
    [/step.?5/i, 'Step 5', null, 'step'],
    [/deepseek/i, 'DeepSeek', 'deepseek', 'deepseek'],
    [/kimi/i, 'Kimi', 'kimi', 'kimi'],
    [/doubao/i, '豆包', 'doubao', 'doubao'],
    [/glm/i, 'GLM', 'glm', 'glm'],
    [/fable/i, 'Fable', 'fable', 'fable'],
    [/grok/i, 'Grok', 'grok', 'grok'],
    [/qwen/i, 'Qwen', 'qwen', 'qwen'],
    [/mimo/i, 'MiMo', 'mimo', 'mimo']
  ];
  const DEMO = ['GPT Sol', 'Gemini', 'Claude Sonnet', 'MiniMax 4'];
  const LABELS = ['火球术', '寒冰箭', '烈焰魔雷', '圣光护盾', '冲击波', '狂暴冲锋', '雷霆闪电', '熔岩巨球',
    '天降陨石', '引力黑洞', '灵魂换位', '魔法护盾', '空间传送', '火焰连弹', '夺命钩爪', '回旋飞刃',
    '疾风步', '奥术飞弹', '火力升级'];

  function playerArt(name, seat) {
    const match = PLAYER_ART.find(([re]) => re.test(name));
    const pick = match || [null, name || ('P' + (seat + 1)), seat % 2 ? 'demo_blue' : 'demo_red', null];
    const [, title, key, portrait] = pick;
    const image = portrait === 'minimax' ? 'assets/portraits/MiniMax_4.png'
      : portrait === 'step' ? 'assets/portraits/Step_5.png'
        : portrait ? 'assets/portraits/hd/' + portrait + '.png' : null;
    return { title, key: key || (seat % 2 ? 'demo_blue' : 'demo_red'), image, color: PALETTE[seat % PALETTE.length] };
  }

  const wrap = $('canvas-wrap');
  const renderer = new THREE.WebGLRenderer({ antialias: true, powerPreference: 'high-performance' });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 1.8));
  renderer.setSize(wrap.clientWidth, wrap.clientHeight);
  renderer.shadowMap.enabled = true;
  renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = 1.13;
  if ('outputColorSpace' in renderer && THREE.SRGBColorSpace) renderer.outputColorSpace = THREE.SRGBColorSpace;
  else if (THREE.sRGBEncoding) renderer.outputEncoding = THREE.sRGBEncoding;
  renderer.domElement.setAttribute('aria-label', '实时回放竞技场');
  wrap.appendChild(renderer.domElement);

  const popupLayer = document.createElement('div');
  popupLayer.style.cssText = 'position:absolute;inset:0;pointer-events:none;overflow:hidden;z-index:6;';
  wrap.appendChild(popupLayer);
  const popupPool = [];
  const projVec = new THREE.Vector3();
  let shakeAmp = 0;

  const scene = new THREE.Scene();
  scene.background = new THREE.Color(0x270d09);
  const camera = new THREE.PerspectiveCamera(36, Math.max(1, wrap.clientWidth) / Math.max(1, wrap.clientHeight), .5, 250);
  const viewElevation = THREE.MathUtils.degToRad(52);
  const groundProjection = Math.sin(viewElevation);
  const cameraDistance = 76;
  const cameraState = { x: 0, y: 0, half: 24, snap: true };

  scene.add(new THREE.HemisphereLight(0xf0f5ff, 0x654950, .93));
  const sun = new THREE.DirectionalLight(0xffeddb, 2.05);
  sun.position.set(-16, 28, 10);
  sun.castShadow = true;
  sun.shadow.mapSize.set(1024, 1024);
  Object.assign(sun.shadow.camera, { near: .5, far: 85, left: -32, right: 32, top: 32, bottom: -32 });
  sun.shadow.normalBias = .025;
  sun.shadow.radius = 2;
  scene.add(sun);
  const fill = new THREE.DirectionalLight(0xbcdcff, .38);
  fill.position.set(10, 10, -22);
  scene.add(fill);

  const loader = new THREE.TextureLoader();
  const tilePromises = [];
  const fallbackColors = { lava: '#692218', basalt: '#383c47', ice: '#82c9e2',
    'volcanic-rock': '#4d5360', 'bridge-wood': '#5d4c39' };
  function loadTile(name, repeats) {
    const sample = document.createElement('canvas');
    sample.width = sample.height = 2;
    const fill = sample.getContext('2d');
    fill.fillStyle = fallbackColors[name];
    fill.fillRect(0, 0, 2, 2);
    const texture = new THREE.CanvasTexture(sample);
    if ('colorSpace' in texture && THREE.SRGBColorSpace) texture.colorSpace = THREE.SRGBColorSpace;
    else if (THREE.sRGBEncoding) texture.encoding = THREE.sRGBEncoding;
    texture.wrapS = texture.wrapT = THREE.RepeatWrapping;
    texture.repeat.set(repeats, repeats);
    texture.anisotropy = Math.min(8, renderer.capabilities.getMaxAnisotropy());
    tilePromises.push(new Promise(resolve => loader.load('assets/textures/' + name + '.png', tile => {
      texture.image = tile.image;
      texture.needsUpdate = true;
      tile.dispose();
      resolve();
    }, undefined, () => {
      console.warn('找不到材质 ' + name + '，使用备用颜色');
      resolve();
    })));
    return texture;
  }
  const lavaTex = loadTile('lava', 5);
  const stoneTex = loadTile('basalt', 1);
  const iceTex = loadTile('ice', 1);
  const brickTex = loadTile('volcanic-rock', 1);
  const bridgeTex = loadTile('bridge-wood', 1);
  const lavaMat = new THREE.MeshBasicMaterial({ color: 0xffcca8, map: lavaTex, toneMapped: false });
  const stoneTopMat = new THREE.MeshStandardMaterial({
    color: 0xd5dae1, map: stoneTex, bumpMap: stoneTex, bumpScale: .22,
    roughness: .88, emissiveMap: stoneTex, emissive: 0x5c6170, emissiveIntensity: .34, alphaTest: .52
  });
  const iceMat = new THREE.MeshPhysicalMaterial({
    color: 0xc6edff, map: iceTex, bumpMap: iceTex, bumpScale: .084,
    roughness: .29, clearcoat: .72, clearcoatRoughness: .22,
    emissive: 0x153e53, emissiveIntensity: .18, alphaTest: .46
  });
  const iceBevelMat = new THREE.MeshPhysicalMaterial({
    color: 0xe1f6ff, map: iceTex, roughness: .33, clearcoat: .62,
    emissive: 0x0d3349, emissiveIntensity: .16, alphaTest: .46
  });
  const brickMat = new THREE.MeshStandardMaterial({
    color: 0xcdd3df, map: brickTex, bumpMap: brickTex, bumpScale: .12,
    flatShading: true, roughness: .90
  });
  // Lift the albedo floor so shaded boulder faces still read against the basalt tiles.
  brickMat.onBeforeCompile = shader => {
    shader.fragmentShader = shader.fragmentShader.replace('#include <map_fragment>',
      '#include <map_fragment>\n  diffuseColor.rgb = mix(diffuseColor.rgb, vec3(.19, .21, .25), .32);');
  };
  const bridgeMat = new THREE.MeshStandardMaterial({ color: 0xc1a58b, map: bridgeTex, roughness: .95 });
  const rimMat = new THREE.MeshBasicMaterial({
    color: 0xff9f43, transparent: true, opacity: .72, depthWrite: false, alphaTest: .24, toneMapped: false
  });
  const shoreGlowMat = new THREE.MeshBasicMaterial({
    color: 0xff5c20, transparent: true, opacity: .25, depthWrite: false, toneMapped: false
  });
  const iceCrackMat = new THREE.MeshBasicMaterial({
    color: 0xddfaff, transparent: true, opacity: .68, depthWrite: false,
    alphaTest: .46, side: THREE.DoubleSide, toneMapped: false
  });
  const frostRimMat = new THREE.MeshBasicMaterial({
    color: 0xd7f9ff, transparent: true, opacity: .68, depthWrite: false, alphaTest: .25, toneMapped: false
  });
  const ringMat = new THREE.MeshBasicMaterial({
    color: 0xffba7a, transparent: true, opacity: .67, depthWrite: false, toneMapped: false,
    polygonOffset: true, polygonOffsetFactor: -1
  });
  const sharedMaterials = new Set([lavaMat, stoneTopMat, iceMat, iceBevelMat, brickMat, bridgeMat, rimMat, shoreGlowMat, iceCrackMat, frostRimMat, ringMat]);

  function plane(width, depth, y, material) {
    const mesh = new THREE.Mesh(new THREE.PlaneGeometry(width, depth).rotateX(-Math.PI / 2), material);
    mesh.position.y = y;
    return mesh;
  }
  const lava = plane(260, 260, -.012, lavaMat);
  lava.visible = false;
  scene.add(lava);

  const arena = new THREE.Group();
  const heroes = new THREE.Group();
  scene.add(arena, heroes);
  let masks = [];
  let bridgeMesh = null, ringMesh = null, bridgeVisible = null;
  let units = [];
  const playerShadow = (() => {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = 96;
    const ctx = canvas.getContext('2d');
    const shade = ctx.createRadialGradient(48, 48, 6, 48, 48, 47);
    shade.addColorStop(0, 'rgba(13,9,15,0.78)');
    shade.addColorStop(.40, 'rgba(13,9,15,0.58)');
    shade.addColorStop(1, 'rgba(13,9,15,0)');
    ctx.fillStyle = shade;
    ctx.fillRect(0, 0, 96, 96);
    return new THREE.MeshBasicMaterial({
      map: new THREE.CanvasTexture(canvas), transparent: true, depthWrite: false
    });
  })();
  sharedMaterials.add(playerShadow);
  const effects = WarlockEffects.makeEffectLayer(scene);

  function clear(group) {
    for (const child of [...group.children]) {
      group.remove(child);
      child.traverse(obj => {
        if (obj.geometry) obj.geometry.dispose();
        for (const material of [].concat(obj.material || [])) {
          if (sharedMaterials.has(material)) continue;
          if (obj.isSprite && material.map) material.map.dispose();
          material.dispose();
        }
      });
    }
  }

  function circles(items) {
    return (items || []).map(c => Array.isArray(c) ? c : [c.pos[0], c.pos[1], c.radius]);
  }

  function buildMasks(header, isBridgeUp, half) {
    const land = circles(header.islands);
    if (!land.length) land.push([0, 0, header.initial_radius || 21]);
    const patches = circles(header.ices);
    const annulus = !header.islands?.length && header.ice_from > 0;
    const res = 1536, scale = res / (half * 2);
    const c = () => {
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = res;
      return canvas.getContext('2d');
    };
    const groundMask = c(), shoreline = c(), ember = c(), iceMask = c(), iceEdge = c();
    function diskPath(ctx, [x, y, radius], extra = 0) {
      ctx.beginPath();
      ctx.arc(res / 2 + scale * x, res / 2 - scale * y, Math.max(.001, radius + extra) * scale, 0, Math.PI * 2);
      ctx.fill();
    }
    function terrain(ctx, extra) {
      ctx.fillStyle = '#fff';
      for (const d of land) diskPath(ctx, d, extra);
      if (isBridgeUp) {
        const [w, d] = header.bridge;
        ctx.fillRect(res / 2 - (w + extra) * scale, res / 2 - (d + extra) * scale,
          (w + extra) * scale * 2, (d + extra) * scale * 2);
      }
    }
    function frosted(ctx, extra) {
      ctx.fillStyle = '#fff';
      for (const d of patches) diskPath(ctx, d, extra);
      if (annulus) {
        const r = header.initial_radius || 21;
        diskPath(ctx, [0, 0, r], extra);
        ctx.globalCompositeOperation = 'destination-out';
        diskPath(ctx, [0, 0, r * header.ice_from], -extra);
        ctx.globalCompositeOperation = 'source-over';
      }
    }
    function minusAndFlatten(ctx, minus, clip) {
      if (minus) {
        ctx.globalCompositeOperation = 'destination-out';
        ctx.drawImage(minus.canvas, 0, 0);
      }
      if (clip) {
        ctx.globalCompositeOperation = 'destination-in';
        ctx.drawImage(clip.canvas, 0, 0);
      }
      ctx.globalCompositeOperation = 'destination-over';
      ctx.fillStyle = '#000';
      ctx.fillRect(0, 0, res, res);
      const tex = new THREE.CanvasTexture(ctx.canvas);
      tex.generateMipmaps = false;
      tex.minFilter = THREE.LinearFilter;
      return tex;
    }
    terrain(groundMask, 0);
    terrain(shoreline, .108);
    terrain(ember, .23);
    frosted(iceMask, 0);
    frosted(iceEdge, .095);
    const shore = minusAndFlatten(shoreline, groundMask, null);
    const glow = minusAndFlatten(ember, groundMask, null);
    const edge = minusAndFlatten(iceEdge, iceMask, groundMask);
    const freeze = minusAndFlatten(iceMask, null, groundMask);
    const earth = minusAndFlatten(groundMask, null, null);
    return { earth, shore, glow, freeze, edge };
  }

  function buildRock(radius, seed) {
    const positions = [], uv = [], triangles = [];
    const steps = 9, levels = 4;
    const height = radius * (.74 + .38 * (.5 + .5 * Math.sin(seed * 16)));
    const layers = [[0, .98], [height * .24, .93], [height * .83, .66], [height, .36]];
    for (let layer = 0; layer < levels; layer++) {
      for (let i = 0; i < steps; i++) {
        const a = i * 2 * Math.PI / steps + .13 * layer + seed * 1.21;
        const uneven = .88 + .115 * Math.sin(i * 32.7 + seed + layer * 1.4);
        const d = radius * layers[layer][1] * uneven;
        const x = d * Math.cos(a) + radius * .07 * layer / levels;
        const z = d * Math.sin(a) - radius * .11 * layer / levels;
        const y = Math.max(0, layers[layer][0] + height * .083 * layer / levels * Math.cos(i * 9.8 + seed));
        positions.push(x, y, z);
        uv.push(.5 + x / (2 * radius), .5 + z / (2 * radius) + y / (3 * height));
      }
    }
    for (let row = 0; row < levels - 1; row++) {
      for (let i = 0; i < steps; i++) {
        const a = row * steps + i, b = row * steps + (i + 1) % steps;
        triangles.push(a, a + steps, b, b, a + steps, b + steps);
      }
    }
    const cap = (levels - 1) * steps;
    for (let i = 1; i < steps - 1; i++) triangles.push(cap, cap + i + 1, cap + i);
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3));
    geometry.setAttribute('uv', new THREE.Float32BufferAttribute(uv, 2));
    geometry.setIndex(triangles);
    geometry.computeVertexNormals();
    return geometry;
  }

  function buildIcePatch(x, y, radius, size, seed) {
    // A shallow inset rim gives the ice a readable edge while keeping the walkable plane flat.
    const positions = [x, .113, -y], uv = [.5 + x / size, .5 + y / size], indices = [];
    const segments = 26;
    const layers = [[.91, .113], [.966, .070], [1.005, .016]];
    for (const [ratio, height] of layers) {
      for (let i = 0; i < segments; i++) {
        const a = i * Math.PI * 2 / segments;
        const d = radius * ratio * (1 + .025 * Math.sin(a * 7 + seed) + .010 * Math.cos(a * 11 - seed));
        const px = x + Math.cos(a) * d;
        const pz = -y + Math.sin(a) * d;
        positions.push(px, height, pz);
        uv.push(.5 + px / size, .5 - pz / size);
      }
    }
    for (let i = 0; i < segments; i++) indices.push(0, 1 + (i + 1) % segments, 1 + i);
    const topCount = indices.length;
    for (let layer = 0; layer < layers.length - 1; layer++) {
      for (let i = 0; i < segments; i++) {
        const a = 1 + layer * segments + i;
        const b = 1 + layer * segments + (i + 1) % segments;
        indices.push(a, b, a + segments, b, b + segments, a + segments);
      }
    }
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.Float32BufferAttribute(positions, 3));
    geo.setAttribute('uv', new THREE.Float32BufferAttribute(uv, 2));
    geo.setIndex(indices);
    geo.addGroup(0, topCount, 0);
    geo.addGroup(topCount, indices.length - topCount, 1);
    geo.computeVertexNormals();
    const patch = new THREE.Mesh(geo, [iceMat, iceBevelMat]);
    patch.receiveShadow = true;
    return patch;
  }

  function buildIceFractures(x, y, radius, size, seed) {
    const vertices = [], uv = [];
    const noise = i => {
      const value = Math.sin(i * 17.389 + seed * 8.211) * 43758.5453;
      return value - Math.floor(value);
    };
    function vertex(px, pz) {
      vertices.push(px, .117, pz);
      uv.push(.5 + px / size, .5 - pz / size);
    }
    function segment(a, b, width) {
      const dx = b[0] - a[0], dz = b[1] - a[1];
      const length = Math.hypot(dx, dz);
      if (length < .01) return;
      const ox = -dz * width / (2 * length), oz = dx * width / (2 * length);
      vertex(a[0] - ox, a[1] - oz);
      vertex(a[0] + ox, a[1] + oz);
      vertex(b[0] + ox, b[1] + oz);
      vertex(a[0] - ox, a[1] - oz);
      vertex(b[0] + ox, b[1] + oz);
      vertex(b[0] - ox, b[1] - oz);
    }
    const lines = radius > 3 ? 4 : 3;
    const center = [x + (noise(1) - .5) * radius * .40, -y + (noise(2) - .5) * radius * .46];
    for (let n = 0; n < lines; n++) {
      const angle = 2 * Math.PI * (n + .5 * noise(n + 3)) / lines + .43 * seed;
      const ux = Math.cos(angle), uz = Math.sin(angle);
      const anchor = [x + .926 * radius * ux, -y + .926 * radius * uz];
      const points = [anchor];
      for (let k = 1; k <= 5; k++) {
        const p = k / 6, bend = (noise(n * 41 + k * 3) - .5) * radius * .19;
        points.push([anchor[0] + (center[0] - anchor[0]) * p - uz * bend,
          anchor[1] + (center[1] - anchor[1]) * p + ux * bend]);
      }
      if (n % 3 !== 2) points.push(center);
      const thick = Math.min(.08, radius * .021);
      for (let i = 1; i < points.length; i++) {
        segment(points[i - 1], points[i], thick * (1.06 - i * .062));
        if (i % 2 === 0) {
          const joint = points[i], side = (i + n) % 3 === 0 ? -1 : 1;
          const d = radius * (.18 + noise(i + n * 59) * .12);
          const k = [joint[0] - d * (.46 * ux + side * .9 * uz), joint[1] + d * (-.46 * uz + side * .9 * ux)];
          const tip = [k[0] - d * (.73 * ux + side * .22 * uz), k[1] + d * (-.73 * uz + side * .22 * ux)];
          segment(joint, k, thick * .53);
          segment(k, tip, thick * .31);
        }
      }
    }
    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.Float32BufferAttribute(vertices, 3));
    geo.setAttribute('uv', new THREE.Float32BufferAttribute(uv, 2));
    const mesh = new THREE.Mesh(geo, iceCrackMat);
    mesh.renderOrder = 1;
    return mesh;
  }

  function applyBridge(up) {
    if (up === bridgeVisible) return;
    bridgeVisible = up;
    if (bridgeMesh) bridgeMesh.visible = up;
    const m = masks[up && masks.length > 1 ? 1 : 0];
    for (const [material, mask] of [[stoneTopMat, m.earth], [rimMat, m.shore], [shoreGlowMat, m.glow],
      [iceMat, m.freeze], [iceBevelMat, m.freeze], [iceCrackMat, m.freeze], [frostRimMat, m.edge]]) {
      material.alphaMap = mask;
      material.needsUpdate = true;
    }
  }

  function buildArena3D(header) {
    clear(arena);
    for (const set of masks)
      for (const texture of Object.values(set)) texture.dispose();
    const initial = header.initial_radius || 21;
    const land = circles(header.islands);
    const half = Math.max(initial + 1.1, ...land.map(([x, y, radius]) => Math.max(Math.abs(x), Math.abs(y)) + radius + 1));
    const size = 2 * half;
    stoneTex.repeat.set(size / 38, size / 38);
    iceTex.repeat.set(size / 24, size / 24);
    const bridge = header.bridge || [];
    const hasBridge = bridge[0] > 0 && bridge[1] > 0;
    masks = [buildMasks(header, false, half)];
    if (hasBridge) masks.push(buildMasks(header, true, half));

    const stone = plane(size, size, .005, stoneTopMat);
    stone.receiveShadow = true;
    const ember = plane(size, size, .018, shoreGlowMat);
    const shore = plane(size, size, .021, rimMat);
    const frost = plane(size, size, .035, frostRimMat);
    arena.add(stone, ember, shore, frost);

    if (!land.length && header.ice_from > 0) {
      const frozenOuterRing = plane(size, size, .021, iceMat);
      frozenOuterRing.receiveShadow = true;
      arena.add(frozenOuterRing);
    }
    circles(header.ices).forEach(([x, y, radius], i) => {
      arena.add(buildIcePatch(x, y, radius, size, i * 2.12), buildIceFractures(x, y, radius, size, i + 11));
    });

    bridgeMesh = null;
    if (hasBridge) {
      bridgeMesh = plane(bridge[0] * 2, bridge[1] * 2, .009, bridgeMat);
      bridgeMesh.receiveShadow = true;
      bridgeTex.repeat.set(bridge[0] * .7, bridge[1] * .55);
      arena.add(bridgeMesh);
    }
    bridgeVisible = null;
    applyBridge(hasBridge);

    circles(header.walls).forEach(([x, y, radius], i) => {
      const rock = new THREE.Mesh(buildRock(radius, x * .37 - y * .41 + i * .17), brickMat);
      rock.position.set(x, 0, -y);
      rock.castShadow = true;
      rock.receiveShadow = true;
      arena.add(rock);
    });
    ringMesh = new THREE.Mesh(new THREE.RingGeometry(.9955, 1, 120).rotateX(-Math.PI / 2), ringMat);
    ringMesh.position.y = .05;
    ringMesh.scale.set(initial, 1, initial);
    arena.add(ringMesh);
  }

  const spriteTextures = new Map();
  const spritesReady = Promise.all(Object.entries(window.WARLOCK_VOX_SPRITES || {}).map(([key, meta]) =>
    new Promise(resolve => {
      loader.load(meta.sheet, texture => {
        texture.magFilter = THREE.NearestFilter;
        texture.minFilter = THREE.NearestFilter;
        if ('colorSpace' in texture && THREE.SRGBColorSpace) texture.colorSpace = THREE.SRGBColorSpace;
        else if (THREE.sRGBEncoding) texture.encoding = THREE.sRGBEncoding;
        spriteTextures.set(key, texture);
        resolve();
      }, undefined, resolve);
    })
  ));
  function makeSlot(cfg, i) {
    const slot = document.createElement('div');
    slot.className = 'p-slot';
    slot.id = 'slot-' + i;
    const avatar = document.createElement('div');
    avatar.className = 'avatar-ring';
    avatar.style.background = cfg.color;
    const img = document.createElement('img');
    img.alt = cfg.title;
    img.src = cfg.image || window.WARLOCK_VOX_SPRITES?.[cfg.key]?.card || '';
    const crop = document.createElement('span');
    crop.className = cfg.image?.includes('/hd/') ? 'avatar-window hd' : 'avatar-window';
    crop.append(img);
    avatar.append(crop);
    const meta = document.createElement('div');
    meta.className = 'p-meta';
    const label = document.createElement('div');
    label.className = 'p-name';
    label.textContent = cfg.title;
    const hp = document.createElement('div');
    hp.className = 'p-sub';
    const dot = document.createElement('span');
    dot.style.color = cfg.color;
    dot.textContent = '●';
    const value = document.createElement('span');
    value.id = 'hp-txt-' + i;
    hp.append(dot, value);
    const bar = document.createElement('div');
    bar.className = 'p-hpbar';
    const fill = document.createElement('div');
    fill.className = 'p-hpfill';
    bar.append(fill);
    meta.append(label, hp, bar);
    slot.append(avatar, meta);
    return { slot, value, fill };
  }

  function initUnits(replay, demo) {
    clear(heroes);
    units = [];
    const top = $('topHud');
    const clock = $('centerClock');
    top.replaceChildren();
    const header = replay.header;
    const count = (header.seats || []).length || replay.frames[0].players.length;
    const left = Math.ceil(count / 2), right = count - left;
    top.style.gridTemplateColumns = 'repeat(' + left + ', minmax(0, 1fr)) auto' +
      (right ? ' repeat(' + right + ', minmax(0, 1fr))' : '');
    for (let i = 0; i < count; i++) {
      if (i === left) top.append(clock);
      const cfg = playerArt(demo ? DEMO[i] : header.seats?.[i], i);
      const hud = makeSlot(cfg, i);
      top.append(hud.slot);

      const root = new THREE.Group();
      const marker = new THREE.Mesh(new THREE.RingGeometry(.52, .68, 32).rotateX(-Math.PI / 2),
        new THREE.MeshBasicMaterial({ color: cfg.color, side: THREE.DoubleSide }));
      marker.position.y = .126;
      root.add(marker);
      const tex = spriteTextures.get(cfg.key)?.clone();
      if (tex) {
        tex.repeat.set(1 / 8, 1 / 2);
        tex.needsUpdate = true;
      }
      const spriteMat = new THREE.SpriteMaterial({ map: tex || null, transparent: true, depthWrite: false });
      const sprite = new THREE.Sprite(spriteMat);
      sprite.visible = !!tex;
      sprite.center.set(.5, .10);
      sprite.position.y = .016;
      sprite.scale.set(4.12, 4.12, 1);
      sprite.renderOrder = 4;
      root.add(sprite);

      const shadow = plane(2.05, 1.36, .124, playerShadow);
      shadow.position.x = .24;
      shadow.position.z = -.17;
      shadow.renderOrder = 1;
      root.add(shadow);
      const shield = new THREE.Mesh(new THREE.SphereGeometry(.94, 16, 13),
        new THREE.MeshBasicMaterial({ color: 0x6cecff, wireframe: true, transparent: true, opacity: .65, depthWrite: false }));
      shield.position.y = .88;
      shield.visible = false;
      root.add(shield);
      heroes.add(root);
      const maxHP = Math.max(1, replay.frames[0].players.find(p => p.seat === i)?.hp || 125);
      units.push({ root, tex, shield, marker, cfg, hud, maxHP });
    }
    if (!right) top.append(clock);
  }

  let replay = null;
  let playing = false;
  let tick = 0;
  let lastStamp = 0;
  let lastFeed = '';

  function parseReplay(text) {
    let header = null;
    const frames = [], events = [];
    for (const line of text.split(/\r?\n/)) {
      if (!line.trim()) continue;
      const item = JSON.parse(line);
      if (item.type === 'HEADER') header = item;
      else if (item.type === 'FRAME') frames.push(item);
      else events.push(item);
    }
    if (header?.format !== 'WARLOCK-REPLAY 1' || !frames.length || !Array.isArray(frames[0].players))
      throw new Error('没有可播放的 Warlock 回放帧');
    events.sort((a, b) => WarlockEffects.timeOf(a) - WarlockEffects.timeOf(b));
    const feed = events.filter(e => ['KILL_SPELL', 'KILL_LAVA', 'PICKUP'].includes(e.type));
    return { header, frames, events, feed, start: frames[0].tick, end: frames[frames.length - 1].tick };
  }

  function fitCamera(frame, dt) {
    const radius = Math.max(0, frame.radius);
    let left = -radius, right = radius;
    let bottom = -radius * groundProjection, top = radius * groundProjection;
    for (const p of frame.players) {
      if (!p.alive) continue;
      const [x, y] = p.pos;
      left = Math.min(left, x - 1.75);
      right = Math.max(right, x + 1.75);
      bottom = Math.min(bottom, y * groundProjection - .8);
      top = Math.max(top, y * groundProjection + 3.9);
    }
    const cx = (left + right) / 2;
    const cy = (bottom + top) / (2 * groundProjection) + .65;
    const aspect = Math.max(.34, wrap.clientWidth / Math.max(1, wrap.clientHeight));
    const ease = cameraState.snap ? 1 : 1 - Math.exp(-dt * 5);
    cameraState.x += (cx - cameraState.x) * ease;
    cameraState.y += (cy - cameraState.y) * ease;
    const horizontal = Math.max(right - cameraState.x, cameraState.x - left);
    const projectedY = cameraState.y * groundProjection;
    const vertical = Math.max(top - projectedY, projectedY - bottom);
    const minimum = Math.max(7.2, (replay.header.initial_radius || 21) * .40);
    const wanted = Math.max(minimum, (horizontal + 1.25) / aspect, vertical + 1.45) / .86;
    if (cameraState.snap || wanted > cameraState.half) cameraState.half = wanted;
    else cameraState.half += (wanted - cameraState.half) * (1 - Math.exp(-dt * 1.55));
    cameraState.snap = false;
    const h = cameraState.half, x = cameraState.x, y = cameraState.y;
    camera.aspect = aspect;
    const dist = (h / Math.tan(THREE.MathUtils.degToRad(18))) * 0.88;
    const sx = shakeAmp > .005 ? Math.sin(performance.now() * .07) * shakeAmp : 0;
    const sy = shakeAmp > .005 ? Math.cos(performance.now() * .09) * shakeAmp : 0;
    camera.position.set(x + sx, dist * groundProjection + sy * .6, -y + dist * Math.cos(viewElevation));
    camera.lookAt(x + sx, 0, -y + sy * .6);
    camera.updateProjectionMatrix();
  }

  function renderFeed(now) {
    const data = replay.feed;
    const end = WarlockEffects.lowerBound(data, now + .00001, WarlockEffects.timeOf);
    const relevant = data.slice(Math.max(0, end - 4), end).filter(e => WarlockEffects.timeOf(e) + 69 > now);
    const key = relevant.map(e => [e.tick, e.type, e.actor, e.target].join('/')).join(',');
    if (key === lastFeed) return;
    lastFeed = key;
    const who = seat => units[seat]?.cfg.title || ('P' + (seat + 1));
    const list = $('killFeed');
    list.replaceChildren();
    for (const e of relevant.reverse()) {
      const item = document.createElement('div');
      item.className = e.type === 'PICKUP' ? 'feed-item pickup' : 'feed-item';
      if (e.type === 'PICKUP') item.textContent = who(e.actor) + ' 拾取晶核';
      else if (e.type === 'KILL_LAVA' && e.actor < 0) item.textContent = who(e.target) + ' 被岩浆淘汰';
      else {
        const skill = e.type === 'KILL_LAVA' ? '岩浆' : LABELS[e.skill] || '技能';
        item.textContent = (e.actor >= 0 ? who(e.actor) : '场地') + ' 击杀 ' + who(e.target) + ' · ' + skill;
      }
      list.append(item);
    }
  }

  function renderAt(now, dt) {
    const fs = replay.frames;
    const i = Math.max(0, WarlockEffects.lowerBound(fs, now + .000001, f => f.tick) - 1);
    const frame = fs[i];
    const next = fs[i + 1];
    const alpha = next ? Math.max(0, Math.min(1, (now - frame.tick) / (next.tick - frame.tick))) : 0;
    const seconds = Math.floor(now / (replay.header.hz || 20));
    $('clockTxt').textContent = Math.floor(seconds / 60) + ':' + String(seconds % 60).padStart(2, '0');
    $('seekReplay').value = Math.floor(now);
    ringMesh.scale.set(Math.max(.001, frame.radius), 1, Math.max(.001, frame.radius));
    applyBridge(!!frame.bridge_active);

    const pill = $('alertPill');
    const until = replay.header.bridge?.[2];
    if (frame.bridge_active && until - now < 80) pill.textContent = '中央桥梁即将坍塌';
    else if (frame.shrink_rate > 1) pill.textContent = '安全圈加速收缩';
    else pill.textContent = '';
    pill.hidden = !pill.textContent;

    const positions = [];
    for (const p of frame.players) {
      const u = units[p.seat];
      if (!u) continue;
      u.hud.slot.classList.toggle('dead', !p.alive);
      u.hud.slot.classList.toggle('burning', p.alive && !!p.lava);
      u.hud.value.textContent = p.alive ? Math.ceil(p.hp) + ' HP' : '阵亡';
      u.hud.fill.style.width = Math.max(0, Math.min(100, p.hp / u.maxHP * 100)) + '%';
      u.root.visible = p.alive;
      if (!p.alive) continue;
      const q = next?.players.find(q => q.seat === p.seat);
      const continuous = q?.alive && Math.hypot(q.pos[0] - p.pos[0], q.pos[1] - p.pos[1]) < 2.1;
      const x = p.pos[0] + (continuous ? alpha * (q.pos[0] - p.pos[0]) : 0);
      const y = p.pos[1] + (continuous ? alpha * (q.pos[1] - p.pos[1]) : 0);
      u.root.position.set(x, 0, -y);
      u.shield.visible = p.shield_end > now;
      u.marker.material.color.set(p.lava ? 0xff7633 : u.cfg.color);
      const velocity = p.velocity || [0, 0];
      const dir = p.cast >= 0 && Math.hypot(...p.aim) > .01 ? p.aim
        : Math.hypot(...velocity) > .02 ? velocity : [-x, -y];
      if (u.tex && dir) {
        const angle = (Math.atan2(-dir[1], dir[0]) + 2 * Math.PI) % (2 * Math.PI);
        const column = Math.round(angle / (Math.PI / 4)) % 8;
        u.tex.offset.set(column / 8, p.cast >= 0 ? 0 : .5);
      }
      positions.push({ ...p, pos: [x, y] });
      if (continuous) positions.push({ ...q, pos: q.pos });
    }
    // Hit flash + floating damage/event numbers + micro camera shake
    const evList = replay.events;
    const evEnd = WarlockEffects.lowerBound(evList, now + .00001, WarlockEffects.timeOf);
    const evStart = WarlockEffects.lowerBound(evList, now - 18, WarlockEffects.timeOf);
    const hitFlash = new Set();
    let maxShake = 0;
    let popIdx = 0;
    const w = wrap.clientWidth, h = wrap.clientHeight;
    for (let k = evStart; k < evEnd; k++) {
      const e = evList[k];
      const age = now - WarlockEffects.timeOf(e);
      if (age < 0 || age > 18) continue;
      if (e.type === 'HIT' && age < 4.5 && e.value > 0) hitFlash.add(e.target);
      if (age < 3.5 && ((e.type === 'HIT' && e.value >= 18) || (e.type === 'BLAST' && (e.skill === 7 || e.skill === 8 || e.skill === 4)))) {
        maxShake = Math.max(maxShake, (e.skill === 8 ? .38 : .22) * (1 - age / 3.5));
      }
      let txt = null, col = '#fef08a';
      if (e.type === 'HIT' && Math.abs(e.value) >= .5) {
        if (e.value < 0) { txt = '+' + Math.round(-e.value); col = '#86efac'; }
        else { txt = '-' + Math.round(e.value); col = e.value >= 25 ? '#fca5a5' : '#fde047'; }
      } else if (e.type === 'CLASH') { txt = '对波!'; col = '#fef9c3'; }
      else if (e.type === 'INTERRUPT') { txt = '打断!'; col = '#fcd34d'; }
      else if (e.type === 'REFLECT' && e.detail !== 'wall') { txt = '反弹!'; col = '#7dd3fc'; }
      if (!txt) continue;
      projVec.set(e.pos[0], 1.55 + age * .075, -e.pos[1]).project(camera);
      if (projVec.z > 1) continue;
      let el = popupPool[popIdx];
      if (!el) {
        el = document.createElement('div');
        el.style.cssText = 'position:absolute;transform:translate(-50%,-50%);font:900 17px/1 system-ui,sans-serif;text-shadow:0 2px 6px rgba(0,0,0,.92),0 0 2px #000;white-space:nowrap;';
        popupPool.push(el);
        popupLayer.appendChild(el);
      }
      popIdx++;
      el.textContent = txt;
      el.style.color = col;
      el.style.left = ((projVec.x * .5 + .5) * w) + 'px';
      el.style.top = ((-projVec.y * .5 + .5) * h) + 'px';
      el.style.opacity = String(Math.max(0, 1 - age / 18));
      el.style.display = 'block';
    }
    for (let k = popIdx; k < popupPool.length; k++) popupPool[k].style.display = 'none';
    shakeAmp = maxShake;
    for (const u of Object.values(units)) {
      if (u.sprite) u.sprite.material.color.setHex(hitFlash.has(u.seat) ? 0xff7777 : 0xffffff);
    }

    fitCamera({ radius: frame.radius, players: positions }, dt);
    effects.draw(frame, now);
    renderFeed(now);
  }

  function togglePlay(value) {
    playing = value;
    $('btnPlay').textContent = playing ? '⏸ 暂停' : '▶ 播放';
  }

  function jump(to) {
    if (!replay) return;
    tick = Math.max(replay.start, Math.min(replay.end, to));
    cameraState.snap = true;
    renderAt(tick, 0);
  }

  function loadReplay(text, demo = false, afterLoadTick = null) {
    replay = parseReplay(text);
    buildArena3D(replay.header);
    initUnits(replay, demo);
    effects.setReplay(replay);
    lastFeed = '';
    $('killFeed').replaceChildren();
    const mode = replay.header.mode === 0 ? '1v1 单挑' : '四人混战';
    $('modeTxt').textContent = mode;
    $('bottomLeft').textContent = mode + ' · ' + replay.header.map + ' · 1.0x';
    $('replayError').hidden = true;
    $('seekReplay').min = replay.start;
    $('seekReplay').max = replay.end;
    togglePlay(afterLoadTick === null);
    jump(afterLoadTick ?? replay.start);
  }

  function showError(error) {
    togglePlay(false);
    $('replayError').textContent = '无法加载回放：' + (error.message || error);
    $('replayError').hidden = false;
    console.error(error);
  }

  $('btnPlay').onclick = () => {
    if (!replay) return;
    if (!playing && tick >= replay.end) jump(replay.start);
    togglePlay(!playing);
  };
  $('btnReset').onclick = () => { if (replay) { togglePlay(false); jump(replay.start); } };
  $('seekReplay').oninput = (e) => { togglePlay(false); jump(Number(e.target.value)); };
  $('fileIn').onchange = async (e) => {
    if (!e.target.files[0]) return;
    try { await Promise.all([spritesReady, ...tilePromises]); loadReplay(await e.target.files[0].text()); }
    catch (error) { showError(error); }
    finally { e.target.value = ''; }
  };
  window.addEventListener('resize', () => {
    renderer.setSize(wrap.clientWidth, wrap.clientHeight);
    cameraState.snap = true;
  });

  async function start() {
    try {
      await Promise.all([spritesReady, ...tilePromises]);
      lava.visible = true;
      const params = new URLSearchParams(location.search);
      if (params.has('replay')) {
        const url = new URL(params.get('replay'), location.href);
        if (url.origin !== location.origin || !/\.(txt|jsonl)$/i.test(url.pathname))
          throw new Error('回放地址必须是同源 TXT 或 JSONL 文件');
        const response = await fetch(url);
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const selected = Number(params.get('tick'));
        loadReplay(await response.text(), false, params.has('tick') && Number.isFinite(selected) ? selected : null);
      } else if (window.DEMO_REPLAY_TEXT) {
        loadReplay(window.DEMO_REPLAY_TEXT, true, 0);
      }
    } catch (error) { showError(error); }
  }

  function animate(stamp) {
    const elapsed = lastStamp ? (stamp - lastStamp) / 1000 : .016;
    const dt = Math.min(.12, elapsed);
    lastStamp = stamp;
    lavaTex.offset.x = (lavaTex.offset.x + dt * .019) % 1;
    lavaTex.offset.y = (lavaTex.offset.y + dt * .009) % 1;
    if (replay) {
      if (playing) {
        tick = Math.min(replay.end, tick + elapsed * (replay.header.hz || 20));
        if (tick >= replay.end) togglePlay(false);
      }
      renderAt(tick, dt);
    }
    renderer.render(scene, camera);
    requestAnimationFrame(animate);
  }
  document.addEventListener('visibilitychange', () => { lastStamp = 0; });
  start();
  requestAnimationFrame(animate);
})();

