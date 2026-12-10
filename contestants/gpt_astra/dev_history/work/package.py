from pathlib import Path
import sys,os,subprocess
root=Path.cwd();w=root/'work'
ver=sys.argv[1];name=sys.argv[2] if len(sys.argv)>2 else 'locked'
d=(w/(ver+'.inc')).read_text()
def cut(s,start,end):
 i=s.index(start);j=s.index(end,i);return s[:i]+s[j:]
def optional(s,start,end):
 return cut(s,start,end) if start in s else s
d=d.replace('return {GRAVITY,METEOR,WIND_STEP};','return {METEOR,ARCANE_LANCE,FIRE_MINE};')
d=d.replace('    Build loadout;\n','').replace('        loadout=gi.builds[gi.seat];\n','')
d=d.replace('    std::array<Vec,64> positions{};\n','').replace('; m.positions[t%64]=e.pos;',';')
d=d.replace('castSince{}, lastCastSample{}','lastCastSample{}').replace('castSince[id]=e.sample_tick;lastCastSample','lastCastSample')
d=d.replace('    Vec refuge{};int refugeTick=-100;\n','').replace('    std::vector<Vec> intercepts;\n','').replace('    double bestMargin=0;\n','')
d=d.replace('        if(ready(SHIELD)&&path.danger>7) {act.skill=SHIELD;act.target=me.pos;return act;}\n','')
d=d.replace('        if(me.cast==DRAIN){act.move={};return act;}\n','')
d=cut(d,'            if(s==TELEPORT||s==WIND_STEP) {','            if(s==SHIELD) continue;')
d=d.replace('            if(s==SHIELD) continue;\n','')
d=cut(d,'                if(s==SHOCKWAVE||s==RUSH) {','                auto c=attack(s,e);')
d=d.replace('for(int s:loadout)','for(int s:info.builds[info.seat])')
d=d.replace('if(best.skill==DRAIN) act.move={};','')
d=d.replace('has(me.seat,SHOCKWAVE)||has(me.seat,RUSH)?2.0:has(me.seat,ARCANE_LANCE)?6.3:12.2','6.3')
d=d.replace('bool area=skill==METEOR||skill==GRAVITY||skill==FIRE_MINE;', 'const bool area=skill==FIRE_MINE;')
d=d.replace('double flight=skill==LIGHTNING?9:skill==METEOR?23:skill==GRAVITY?11:\n                      skill==FIRE_MINE?15:', 'double flight=area?15:')
d=d.replace('if(!area&&skill!=MAGMA_ORB) ray=rayLength(launch,dir,skill==LIGHTNING?0:sk.radius,ray);','if(!area) ray=rayLength(launch,dir,sk.radius,ray);')
d=d.replace('if(e!=id&&!area&&skill!=LIGHTNING)', 'if(e!=id&&!area)')
d=d.replace('                    if(skill==FIRE_BARRAGE) r+=.085*length(loc-launch);\n','')
d=d.replace('double prob=0, weightedDamage=0;', 'double prob=0;')
d=d.replace('                    weightedDamage+=p*w*(skill==METEOR?1.-.35*std::min(1.,d/2.5):1.);\n','')
d=d.replace('                if(skill==HOOK) push=dir*-1;\n','').replace('                if(skill==GRAVITY) impulse=0;\n','')
d=d.replace('weightedDamage*sk.damage','prob*sk.damage')
d=cut(d,'                if(skill==GRAVITY) {','                if(skill==FIRE_MINE) value*=.83;')
d=cut(d,'            if(skill==METEOR) {\n                Vec own=','            if(total>best.score) best={total,skill')
d=d.replace('    Cast attack(int skill,int id) const {','    // Meteor has its own warning-window model. Fireball and single-target mine use the weighted paths.\n    Cast attack(int skill,int id) const {')
d=d.replace('    void forecast(const PlayerView& e) {','    // Past prediction error determines the mixture separately at short, middle and long horizons.\n    void forecast(const PlayerView& e) {')
d=d.replace('    Vec movement(Route& bestRoute) {','    // Compare the first second of each steering choice, including swept bullet contacts.\n    Vec movement(Route& bestRoute) {')
d=d.replace('    Cast mine() const {','    // A placed mine arms at tick 12 including windup, then explodes seven ticks after contact.\n    Cast mine() const {')
h=(root/'warlock.hpp').read_text().split('// The authority')[0]
h=cut(h,'inline Map read_map(','using Build =')
h=cut(h,'inline bool valid_build(','struct GameInfo')
h=cut(h,'inline void put_map(','inline void get_map(')
h=cut(h,'inline std::string init_line(','inline void get_player(')
h=cut(h,'template<class T, class F>\ninline void put_list(','template<class T, class F>\ninline void get_list(')
h=cut(h,'inline std::string obs_line(','inline bool read_obs(')
phys=(root/'warlock.hpp').read_text().split('namespace physics {',1)[1].split('} // namespace physics',1)[0]
phys=cut(phys,'struct WallHit','inline Vec along_wall(')
phys=phys.split('inline Vec blink_landing')[0]
src='// Warlock AI Arena 1.2. Public protocol and geometry are included for standalone C++17 compilation.\n'+h+'\nnamespace physics {'+phys+'}\n} // namespace warlock\n#endif\n\n'+d+'\nWARLOCK_MAIN(tactics::Bot)\n'
(w/(name+'.cpp')).write_text(src,encoding='utf8')
env=dict(os.environ,TMP=str(w/'tmp'),TEMP=str(w/'tmp'))
subprocess.run([sys.executable,'-B','build.py',str(w/(name+'.cpp')),'-o',str(w/(name+'.exe'))],env=env,check=True)
