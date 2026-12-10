/* Replay effects are reconstructed from the referee timeline, including after a seek. */
(() => {
  'use strict';
  const colors = {
    spark: 0xffb44f, ice: 0x8fe6ff, gravity: 0xb47bff, meteor: 0xff6229,
    pickup: 0x70ffd1, shock: 0xffe48a, hook: 0x34d399, boom: 0xa3e635,
    wind: 0x5eead4, lance: 0xe879f9, clash: 0xfff3b0, shield: 0x38bdf8,
    drain: 0xfacc15, firepower: 0xff7b29
  };
  const duration = {
    wall: 10, ice: 16, gravity: 19, meteor: 22, lightning: 13, pickup: 24,
    hit: 11, fireball: 13, magma: 18, shockwave: 14, mine: 16, barrage: 10,
    hook: 12, boom: 12, lance: 14, clash: 12, warp: 13, interrupt: 14,
    drain: 15, reflect: 12
  };
  const skillColor = {
    0: 0xff8c32, 1: 0x7bddff, 2: 0xff6b2b, 3: 0xfacc15, 4: 0xffe066,
    5: 0xff7849, 6: 0x60a5fa, 7: 0xff4518, 8: 0xff5a1f, 9: 0xb47bff,
    10: 0xc084fc, 11: 0x38bdf8, 12: 0x22d3ee, 13: 0xffcc4d, 14: 0x34d399,
    15: 0xa3e635, 16: 0x5eead4, 17: 0xe879f9, 18: 0xff7b29
  };
  const timeOf = e => e.tick + (Number.isFinite(e.phase) ? e.phase : 0);

  function effectOf(e) {
    if (e.type === 'REFLECT') return e.detail === 'wall' ? 'wall' : 'reflect';
    if (e.type === 'PICKUP') return 'pickup';
    if (e.type === 'CLASH') return 'clash';
    if (e.type === 'INTERRUPT') return 'interrupt';
    if (e.type === 'TELEPORT' || e.type === 'SWAP') return 'warp';
    if (e.type === 'CAST_FIRE' && e.skill === 3) return 'drain';
    if (e.type === 'BLAST' && e.detail === 'impact') {
      const map = {
        0: 'fireball', 1: 'ice', 2: 'mine', 4: 'shockwave', 6: 'lightning',
        7: 'magma', 8: 'meteor', 9: 'gravity', 13: 'barrage', 14: 'hook',
        15: 'boom', 17: 'lance'
      };
      return map[e.skill] || 'fireball';
    }
    if (e.type === 'HIT') return 'hit';
    return null;
  }

  function lowerBound(items, target, key) {
    let lo = 0, hi = items.length;
    while (lo < hi) {
      const mid = (lo + hi) >>> 1;
      if (key(items[mid]) < target) lo = mid + 1;
      else hi = mid;
    }
    return lo;
  }

  function projectedRange(origin, direction, header, limit) {
    let range = limit;
    const [dx, dy] = direction;
    const bound = header.bound || 36;
    if (dx) range = Math.min(range, ((dx > 0 ? bound : -bound) - origin[0]) / dx);
    if (dy) range = Math.min(range, ((dy > 0 ? bound : -bound) - origin[1]) / dy);
    for (const wall of header.walls || []) {
      const pos = Array.isArray(wall) ? wall : wall.pos;
      const radius = Array.isArray(wall) ? wall[2] : wall.radius;
      const x = origin[0] - pos[0], y = origin[1] - pos[1];
      const b = x * dx + y * dy;
      const disc = b * b - (x * x + y * y - radius * radius);
      if (disc >= 0 && b <= 0) range = Math.min(range, Math.max(0, -b - Math.sqrt(disc)));
    }
    return Math.max(0, range);
  }

  function makeEffectLayer(scene) {
    const group = new THREE.Group();
    scene.add(group);
    const geo = {
      disk: new THREE.CircleGeometry(1, 54).rotateX(-Math.PI / 2),
      ring: new THREE.RingGeometry(.86, 1, 64).rotateX(-Math.PI / 2),
      orb: new THREE.SphereGeometry(1, 14, 10),
      crystal: new THREE.OctahedronGeometry(1, 0),
      dash: new THREE.CylinderGeometry(1, 1, 1, 7),
      blade: new THREE.BoxGeometry(1, .16, .28)
    };
    const pools = {};
    let events = [];
    let warningById = new Map();
    let header = {};
    const up = new THREE.Vector3(0, 1, 0), axis = new THREE.Vector3();

    function mesh(kind, color, alpha, additive = false) {
      const key = kind + (additive ? '-add' : '');
      const pool = pools[key] || (pools[key] = { n: 0, items: [] });
      const idx = pool.n++;
      let m = pool.items[idx];
      if (!m) {
        m = new THREE.Mesh(geo[kind], new THREE.MeshBasicMaterial({
          transparent: true, depthWrite: false, side: THREE.DoubleSide,
          blending: additive ? THREE.AdditiveBlending : THREE.NormalBlending, toneMapped: false
        }));
        m.renderOrder = kind === 'disk' || kind === 'ring' ? 2 : 3;
        pool.items.push(m);
        group.add(m);
      }
      m.material.color.setHex(color);
      m.material.opacity = Math.max(0, Math.min(1, alpha));
      m.visible = true;
      m.quaternion.identity();
      m.scale.set(1, 1, 1);
      return m;
    }

    function ground(kind, pos, r, color, alpha, height = .065, additive = false) {
      const m = mesh(kind, color, alpha, additive);
      m.position.set(pos[0], height, -pos[1]);
      m.scale.set(r, 1, r);
      return m;
    }

    function point(kind, x, y, z, r, color, alpha, elong = 1, additive = false) {
      const m = mesh(kind, color, alpha, additive);
      m.position.set(x, y, z);
      m.scale.set(r, r * elong, r);
      return m;
    }

    function line(a, b, radius, color, alpha) {
      axis.set(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
      const len = axis.length();
      if (len < .001) return;
      const m = mesh('dash', color, alpha, true);
      m.position.set((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2);
      m.quaternion.setFromUnitVectors(up, axis.divideScalar(len));
      m.scale.set(radius, len, radius);
    }

    function sparks(e, progress, color, radius, count, shards = false, direction = null, baseY = .22) {
      const [x, y] = e.pos;
      const phase = (e.id || e.tick) % 31;
      for (let i = 0; i < count; i++) {
        const angle = direction === null ? 2 * Math.PI * i / count + phase * .18
          : direction + (i / Math.max(1, count - 1) - .5) * 2.18 + .19 * Math.sin(i * 27 + phase);
        const d = radius * (.35 + .65 * ((i * .618) % 1)) * (progress + .12);
        const h = baseY + Math.sin(Math.PI * progress) * (.44 + .32 * (i % 3));
        const px = x + d * Math.cos(angle), pz = -y - d * Math.sin(angle);
        const size = (.045 + .055 * ((i * .37) % 1)) * (1 - .5 * progress);
        const alpha = (1 - progress) * .96;
        if (shards) {
          const shard = point('crystal', px, h, pz, size * 1.85, color, alpha, 1.9, true);
          shard.rotation.set(progress * 5 + i, angle, i + progress * 2);
        } else {
          line([px, h, pz], [px - Math.cos(angle) * .28, Math.max(.05, h * .72), pz + Math.sin(angle) * .28],
            size * .65, color, alpha);
        }
      }
    }

    function beam(e, progress) {
      const w = warningById.get(e.id);
      const direction = w?.direction || e.direction || [1, 0];
      const len = Math.hypot(...direction) || 1;
      const unit = [direction[0] / len, direction[1] / len];
      const range = w?.range ?? projectedRange(e.pos, unit, header, 16);
      const start = [e.pos[0], .92, -e.pos[1]];
      const finish = [start[0] + unit[0] * range, .92, start[2] - unit[1] * range];
      const power = (1 - progress) ** 1.6;
      line(start, finish, .28, 0x3b82f6, .58 * power);
      line(start, finish, .08, 0xe3faff, power);
      for (let strand = 0; strand < 3; strand++) {
        let previous = start;
        for (let i = 1; i <= 8; i++) {
          const d = range * i / 8;
          const bend = i === 8 ? 0 : Math.sin(i * 19.81 + strand * 2.1 + progress * 8) * (.26 + .16 * strand);
          const next = [start[0] + unit[0] * d - unit[1] * bend, .92 + bend * .8,
            start[2] - unit[1] * d - unit[0] * bend];
          line(previous, next, .042, 0x93c5fd, power * .92);
          previous = next;
        }
      }
      ground('ring', e.pos, .4 + progress * 1.1, 0x60a5fa, .6 * power, .09, true);
    }

    function fields(frame, now) {
      for (const f of frame.fields || []) {
        const r = f.radius || 3.5;
        const phase = now * .107 + (f.id % 11) * .14;
        const life = Math.max(.25, Math.min(1, ((f.end_at ?? f.end_tick ?? now + 1) - now) / 7));
        ground('disk', f.pos, r, 0x462b7b, .36 * life);
        ground('disk', f.pos, r * .28, 0x0f081a, .94 * life, .074);
        ground('ring', f.pos, r, colors.gravity, .58 * life, .081, true);
        const [x, y] = f.pos;
        for (let arm = 0; arm < 3; arm++) {
          const base = phase + arm * 2 * Math.PI / 3;
          let previous = null;
          for (let i = 0; i <= 10; i++) {
            const turn = i / 10, d = r * (.16 + .8 * turn), a = base + turn * 3.6;
            const p = [x + d * Math.cos(a), .097 + .19 * (1 - turn), -y + d * Math.sin(a)];
            if (previous) line(previous, p, .042 + .03 * (1 - turn), 0xc59cff, (.78 - turn * .35) * life);
            previous = p;
          }
        }
      }
    }

    function warnings(frame, now) {
      for (const w of frame.warnings || []) {
        const left = Math.max(0, w.fire_tick - now);
        const pulse = .72 + .28 * Math.sin(now * .75);
        if (w.skill === 8) {
          const r = w.radius || 2.5;
          ground('disk', w.pos, r, 0xf13b19, .26 * pulse, .060);
          ground('ring', w.pos, r, 0xff9554, .96 * pulse, .078, true);
          ground('ring', w.pos, r * (.20 + .8 * Math.min(1, left / 24)), 0xffd091, .84, .082, true);
          if (left < 14) {
            const [x, y] = w.pos;
            const h = Math.max(.4, left * 1.15 + .32), drift = left * .19;
            const m = point('crystal', x + drift, h, -y + drift * .39, .78, 0xff572c, .96, 1.2, true);
            m.rotation.x = now * .25;
            line([x + drift, h, -y + drift * .39],
              [x + drift + .86, h + 3.4, -y + drift * .39 + .28], .22, 0xffa64b, .66);
          }
        } else if (w.skill === 6) {
          const [x, y] = w.pos, [dx, dy] = w.direction;
          line([x, .082, -y], [x + dx * w.range, .082, -y - dy * w.range], .048, 0x85cfff, .62 * pulse);
        }
      }
    }

    function objects(frame, now) {
      const playerMap = new Map();
      const builds = header.builds || [];
      for (const p of frame.players || []) {
        if (!p.alive) continue;
        playerMap.set(p.seat, p);
        const b = builds[p.seat];
        if (Array.isArray(b) && b.includes(18)) {
          const pulse = .55 + .25 * Math.sin(now * .35 + p.seat);
          ground('ring', p.pos, .72, colors.firepower, pulse, .072, true);
        }
        if (p.rush_end > now) {
          const v = p.velocity || [0, 0];
          const spd = Math.hypot(...v) || 1;
          const [x, y] = p.pos;
          line([x, .55, -y], [x - v[0] / spd * 1.15, .55, -y + v[1] / spd * 1.15], .16, 0xff7849, .58);
          ground('ring', p.pos, .68, 0xff9f43, .5, .08, true);
        }
      }

      for (const s of frame.projectiles || []) {
        const r = Math.max(.14, s.radius || .22);
        const color = skillColor[s.skill] || 0xffe5a0;
        const [x, y] = s.pos;
        const v = s.vel || s.velocity || [0, 0];
        const spd = Math.hypot(v[0], v[1]) || 1;

        if (s.skill === 14) {
          // Hook: emerald crystal + taut chain back to caster
          point('orb', x, .62, -y, r * 1.5, color, .35, 1, true);
          const claw = point('crystal', x, .62, -y, r * 1.25, 0xa7f3d0, .98, 1.5, true);
          claw.rotation.set(now * .4, Math.atan2(v[1], v[0]), 0);
          const owner = playerMap.get(s.owner);
          if (owner) {
            line([owner.pos[0], .62, -owner.pos[1]], [x, .62, -y], .055, color, .82);
          }
          continue;
        }

        if (s.skill === 15) {
          // Boomerang: spinning lime cross-blade + aura ring
          const spin = now * .55 + (s.id || 0);
          const b1 = mesh('blade', color, .96, true);
          b1.position.set(x, .64, -y);
          b1.scale.set(r * 2.5, 1.1, r * 1.4);
          b1.rotation.y = spin;
          const b2 = mesh('blade', 0xecfccb, .92, true);
          b2.position.set(x, .64, -y);
          b2.scale.set(r * 2.5, 1.1, r * 1.4);
          b2.rotation.y = spin + Math.PI / 2;
          point('orb', x, .64, -y, r * 1.3, color, .22, 1, true);
          continue;
        }

        if (s.skill === 17) {
          // Arcane Lance: bright homing magenta spear + trail
          point('orb', x, .62, -y, r * 1.75, color, .36, 1, true);
          const lance = point('crystal', x, .62, -y, r * 1.15, 0xf5d0fe, .98, 1.8, true);
          lance.rotation.y = Math.atan2(v[1], v[0]);
          line([x, .62, -y], [x - v[0] / spd * 1.55, .62, -y + v[1] / spd * 1.55], r * .55, color, .78);
          continue;
        }

        point('orb', x, .60, -y, r * 1.65, color, .34, 1, true);
        const core = point(s.skill === 1 ? 'crystal' : 'orb', x, .60, -y, r * 1.05, color, .98, 1, true);
        if (s.skill === 1) core.rotation.z = .54 + now * .28;
        if (spd > .01 && s.skill !== 1) {
          const tail = s.skill === 7 ? 4.8 : 4.2;
          line([x, .60, -y], [x - v[0] / spd * r * tail, .60, -y + v[1] / spd * r * tail], r * .46, color, .74);
        } else if (s.skill === 1 && spd > .01) {
          line([x, .60, -y], [x - v[0] / spd * r * 3.5, .60, -y + v[1] / spd * r * 3.5], r * .28, 0xcffafe, .65);
        }
      }

      for (const mine of frame.mines || []) {
        const pulse = .6 + .32 * Math.sin(now * .35 + (mine.id || 0));
        ground('disk', mine.pos, .64, 0x9a3412, .72);
        ground('ring', mine.pos, .98, 0xff9f60, pulse, .078, true);
        point('orb', mine.pos[0], .22, -mine.pos[1], .22, 0xff5a1f, .9, 1, true);
      }
      for (const rune of frame.runes || []) {
        ground('ring', rune.pos, rune.radius || .82, 0x60ffc0, .78, .1, true);
        const m = point('crystal', rune.pos[0], .95 + .16 * Math.sin(now * .16), -rune.pos[1], .45, 0x54ffc4, .98, 1.55, true);
        m.rotation.y = now * .09;
      }
    }

    function renderEvent(e, type, p) {
      const fade = 1 - p;
      const sc = skillColor[e.skill] || 0xff9b43;
      switch (type) {
        case 'wall': {
          const dir = e.direction || [1, 0];
          sparks(e, p, sc, 1.45, 14, false, Math.atan2(dir[1], dir[0]), .36);
          ground('ring', e.pos, .25 + p * .78, sc, .82 * fade, .11, true);
          break;
        }
        case 'reflect':
          ground('ring', e.pos, .55 + p * 1.15, colors.shield, .95 * fade, .12, true);
          sparks(e, p, 0x7dd3fc, 1.6, 12, true, null, .45);
          break;
        case 'fireball':
          ground('disk', e.pos, 1.05 * (1 - .3 * p), 0xff5a1f, .42 * fade, .08, true);
          ground('ring', e.pos, .45 + p * 1.15, 0xffb44f, .94 * fade, .10, true);
          sparks(e, p, 0xff9b43, 1.75, 14, false, null, .45);
          break;
        case 'barrage':
          ground('ring', e.pos, .3 + p * .85, 0xffd166, .9 * fade, .10, true);
          sparks(e, p, 0xffcc4d, 1.25, 9, false, null, .45);
          break;
        case 'mine':
          ground('disk', e.pos, e.value || 2.4, 0xff4518, .48 * fade, .08, true);
          ground('ring', e.pos, (e.value || 2.4) * (.35 + p * .75), 0xffa64b, .96 * fade, .10, true);
          sparks(e, p, 0xff7b29, 2.5, 18, false, null, .35);
          break;
        case 'magma':
          ground('disk', e.pos, 1.85, 0xff3b0f, .56 * fade, .084, true);
          ground('ring', e.pos, .6 + p * 2.1, 0xff9f43, .98 * fade, .10, true);
          point('orb', e.pos[0], .65, -e.pos[1], 1.1 * (1 - p), 0xff6b2b, .65 * fade, 1, true);
          sparks(e, p, 0xff8c32, 2.75, 22, false, null, .45);
          break;
        case 'shockwave':
          ground('disk', e.pos, (e.value || 2.8) * (.2 + .8 * p), 0xfde047, .26 * fade, .08, true);
          ground('ring', e.pos, (e.value || 2.8) * (.25 + .85 * p), 0xfef08a, .98 * fade, .10, true);
          ground('ring', e.pos, (e.value || 2.8) * (.1 + .55 * p), 0xffffff, .85 * fade, .11, true);
          sparks(e, p, 0xffe066, 2.6, 16, false, null, .35);
          break;
        case 'ice':
          ground('disk', e.pos, 2.2, 0x58c9ff, .35 * fade, .070, true);
          ground('ring', e.pos, 2.2, 0x8ae3ff, .72 * fade, .090, true);
          ground('ring', e.pos, 2.2 * (.25 + p * .8), 0xdeffff, .98 * fade, .105, true);
          sparks(e, p, 0xbdefff, 2.3, 15, true, null, .35);
          break;
        case 'gravity':
          ground('disk', e.pos, e.value || 3.5, 0x5f24b5, .36 * fade, .082, true);
          ground('ring', e.pos, (e.value || 3.5) * (.38 + p * .62), 0xcd98ff, .96 * fade, .096, true);
          sparks(e, p, colors.gravity, 2.8, 14);
          break;
        case 'meteor':
          ground('disk', e.pos, e.value || 2.5, 0xff4019, .66 * fade, .083, true);
          ground('ring', e.pos, (e.value || 2.5) * (.45 + p * .8), 0xffa862, .98 * fade, .095, true);
          point('orb', e.pos[0], .55, -e.pos[1], (e.value || 2.5) * .65 * (1 - p), 0xff9248, .55 * fade, 1, true);
          sparks(e, p, 0xffa463, 3.2, 24);
          break;
        case 'lightning': beam(e, p); break;
        case 'hook':
          ground('ring', e.pos, .35 + p * 1.0, colors.hook, .92 * fade, .10, true);
          sparks(e, p, 0x6ee7b7, 1.5, 11, true, null, .45);
          break;
        case 'boom':
          ground('ring', e.pos, .35 + p * 1.05, colors.boom, .92 * fade, .10, true);
          sparks(e, p, 0xd9f99d, 1.55, 11, true, null, .45);
          break;
        case 'lance':
          ground('disk', e.pos, .95, colors.lance, .4 * fade, .08, true);
          ground('ring', e.pos, .4 + p * 1.45, 0xf5d0fe, .98 * fade, .10, true);
          sparks(e, p, colors.lance, 2.1, 16, true, null, .48);
          break;
        case 'clash':
          ground('ring', e.pos, .35 + p * 1.35, colors.clash, .98 * fade, .11, true);
          point('orb', e.pos[0], .60, -e.pos[1], .6 * (1 - p), 0xffffff, .9 * fade, 1, true);
          sparks(e, p, colors.clash, 1.9, 14, true, null, .55);
          break;
        case 'warp': {
          const dx = e.direction?.[0] || 0, dy = e.direction?.[1] || 0;
          const dest = [e.pos[0] + dx, e.pos[1] + dy];
          const wc = e.skill === 10 ? 0xc084fc : e.skill === 16 ? colors.wind : 0x22d3ee;
          ground('ring', e.pos, .4 + p * .95, wc, .85 * fade, .10, true);
          ground('ring', dest, .35 + p * 1.15, wc, .95 * fade, .10, true);
          line([e.pos[0], .65, -e.pos[1]], [dest[0], .65, -dest[1]], .09 * fade, wc, .75 * fade);
          break;
        }
        case 'drain':
          ground('ring', e.pos, .6 + p * 1.1, colors.drain, .92 * fade, .10, true);
          sparks(e, p, 0xfef08a, 1.4, 10, true, null, .35);
          break;
        case 'interrupt':
          ground('ring', e.pos, .55 + p * .95, 0xfbbf24, .95 * fade, .12, true);
          sparks(e, p, 0xfde047, 1.3, 8, true, null, .8);
          break;
        case 'pickup':
          ground('ring', e.pos, .73 + p * 1.29, colors.pickup, .95 * fade, .090, true);
          sparks(e, p, colors.pickup, 1.65, 12, true);
          break;
        case 'hit': {
          const dir = e.direction && Math.hypot(...e.direction) > .01 ? Math.atan2(e.direction[1], e.direction[0]) : null;
          const hc = e.value < 0 ? colors.drain : sc;
          ground('ring', e.pos, .42 + p * 1.18, hc, .94 * fade, .10, true);
          point('orb', e.pos[0], .68, -e.pos[1], .52 * (1 - p), 0xffffff, .72 * fade, 1, true);
          sparks(e, p, hc, 1.65, 10, e.skill === 1 || e.skill === 17, dir, .5);
          break;
        }
      }
    }

    return {
      setReplay(replay) {
        header = replay.header;
        events = replay.events.map(e => ({ e, type: effectOf(e), time: timeOf(e) })).filter(x => x.type);
        warningById = new Map();
        for (const f of replay.frames)
          for (const w of f.warnings || [])
            if (!warningById.has(w.id)) warningById.set(w.id, w);
      },
      draw(frame, now) {
        for (const pool of Object.values(pools)) pool.n = 0;
        objects(frame, now);
        fields(frame, now);
        warnings(frame, now);
        for (let i = lowerBound(events, now - 26, item => item.time); i < events.length; i++) {
          const item = events[i];
          if (item.time > now) break;
          const p = (now - item.time) / duration[item.type];
          if (p < 1) renderEvent(item.e, item.type, p);
        }
        for (const pool of Object.values(pools))
          for (let i = pool.n; i < pool.items.length; i++) pool.items[i].visible = false;
      }
    };
  }

  window.WarlockEffects = { makeEffectLayer, timeOf, lowerBound };
})();
