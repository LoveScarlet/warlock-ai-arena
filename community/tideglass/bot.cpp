// Tideglass | Codex | Warlock Arena, local challenge
#include "warlock.hpp"

using namespace warlock;

struct Bot {
    GameInfo game;
    const Observation* obs = nullptr;
    int now = 0, alive = 0, focus = -1, strafe = 1;
    int switchAt = 0, pullTicks = 0, immune = 0;
    Vec prevMove, pull;
    double radius = 0, shrink = 0;
    std::array<Vec, MAX_PLAYERS> running{};
    std::array<int, MAX_PLAYERS> shieldCD{};
    std::array<Vec, 24> dirs{};
    std::array<bool, SKILL_COUNT> have{};
    struct Track {
        int id;
        Vec pos, kb, run, forward, mean;
        double dist;
    };
    std::vector<Track> foes;
    struct Hazard {
        Vec pos, vel;
        double r, cost, until;
        int skill, owner;
        double from=0;
    };
    std::vector<Hazard> hazards;
    Vec goal;
    double seek = 0;
    static double len(Vec a) { return std::sqrt(norm2(a)); }
    static Vec dir(Vec a) { return a / std::max(1e-8, len(a)); }
    static Vec cap(Vec a, double v) { return norm2(a) > v*v ? dir(a)*v : a; }
    static double sq(double a) { return a*a; }
    static double pos(double a) { return std::max(0.,a); }
    static Vec perp(Vec a) { return {-a.y,a.x}; }
    static Vec toward(Vec p, Vec q, double n) { return p + cap(q-p,n); }
    double ring(int k) const { return std::max(0., radius-shrink*k); }
    const PlayerView& me() const { return obs->self(); }
    const Map& map() const { return game.map; }
    bool live(int s, int lead=0) const { return have[s] && me().cd_end[s] <= now+lead; }
    bool owns(int i, int s) const {
        auto& b=game.builds[i];
        return std::find(b.begin(),b.end(),s)!=b.end();
    }
    Build choose_build(const GameInfo& gi) {
        // Blink across short-lived bridges and in exposed free-for-alls.
        // Elsewhere, deny return paths with hidden mines.
        bool mobile = gi.map.bridge_until>0 ||
            (gi.mode==1 && gi.map.walls.empty() && gi.map.islands.empty());
        return {GRAVITY, METEOR, mobile ? WIND_STEP : FIRE_MINE};
    }
    void init(const GameInfo& gi) {
        game=gi;
        for (int s:gi.builds[gi.seat]) have[s]=true;
        for (int i=0;i<24;i++) dirs[i]=rotate({1,0},i*PI/12);
        strafe=gi.seat%2 ? 1 : -1;
    }
    // Slide around solid disks instead of valuing interior destinations.
    Vec slide(Vec p, Vec step, Vec& kb) const {
        Vec q=p+step;
        for (auto& w:map().walls) {
            const double r=w.radius+BODY_R;
            if (norm2(q-w.pos)>=r*r) continue;
            Vec n=dir(q-w.pos);
            q=w.pos+n*(r+.00001);
            kb=physics::along_wall(kb,n);
        }
        return q;
    }
    Vec clampOpen(Vec p) const {
        Vec k;
        return slide(p,{},k);
    }
    bool clear(Vec p, Vec q, double r) const {
        Vec step=q-p;
        const double inv=1/std::max(1e-9,norm2(step));
        for (auto& w:map().walls) {
            Vec d=w.pos-p;
            if (norm2(d-step*std::clamp(dot(d,step)*inv,0.,1.)) < sq(w.radius+r-.0001))
                return false;
        }
        return true;
    }
    Vec project(Vec p, Vec k, Vec v, int n, int start=0) const {
        for (int j=0;j<n;j++) {
            double f=map().friction(p,radius,game.initial_ring,now+start+j);
            p=slide(p,(k+cap(v,norm2(k)>25 ? 1.5 : 5))*DT,k);
            k=k*f;
        }
        return p;
    }
    void track() {
        foes.clear();
        for (auto& e:obs->players) {
            if (!e.alive || e.team==me().team) continue;
            int lag=now-e.sample_tick;
            Vec run=cap(e.velocity-e.knockback,RUN_V);
            running[e.seat]=running[e.seat]*.78+run*.22;
            if (e.shield_end>0) shieldCD[e.seat]=e.shield_end-10+SKILLS[SHIELD].cooldown;
            Vec p=e.pos,k=e.knockback;
            for (int i=0;i<lag;i++) {
                double f=map().friction(p,radius,game.initial_ring,now);
                Vec v=e.rush_end>e.sample_tick+i ? e.velocity-k : run;
                p=slide(p,(v+k)*DT,k);
                k=k*f;
            }
            Vec fwd=running[e.seat]*.35+run*.65;
            Vec mean=dir(Vec{}-p)*3.4;
            if (!obs->runes.empty() && len(obs->runes[0].pos-p)<8)
                mean=dir(obs->runes[0].pos-p)*4.3;
            if (map().safe(p,radius,now) && len(p)<radius*.73) mean=mean*.55+fwd*.45;
            foes.push_back({e.seat,p,k,run,fwd,mean,len(p-me().pos)});
        }
        alive=int(foes.size())+1;
        if (now>=switchAt) {
            switchAt=now+12+(now*37+game.seat*5)%11;
            strafe=-strafe;
        }
        // Pull is private to the engine. Reconstruct it from observed fields.
        double near=INF;
        Vec offset;
        for (auto& f:obs->fields) {
            if (f.owner==game.seat || f.end_at<=now) continue;
            double r=len(f.pos-me().pos);
            if (r<f.radius+BODY_R && r<near) { near=r;offset=f.pos-me().pos; }
        }
        if (near==INF || now<immune) { pull={};pullTicks=0; }
        else {
            if (!pullTicks) pullTicks=std::min(4,now-obs->delayed_tick);
            pull=cap(dir(offset)*.575+pull,5.5);
            if (++pullTicks==26) { immune=now+28;pullTicks=0; }
        }
    }
    void threats() {
        hazards.clear();
        for (auto& b:obs->projectiles) {
            if (b.owner==game.seat) continue;
            double speed=len(b.velocity);
            if (speed<1 || (b.skill==BOOMERANG && speed<15)) continue;
            double delay=(now-b.sample_tick)*DT;
            double time=b.remaining/speed-delay;
            if (time<=0) continue;
            Vec p=b.pos+b.velocity*delay;
            bool home=b.skill==ARCANE_LANCE && !b.reflected;
            if (!home && b.skill!=MAGMA_ORB && b.skill!=FIREBALL) {
                for (auto& w:physics::walls(map(),b.pos,b.velocity,b.radius,b.remaining/speed))
                    time=std::min(time,w.time-delay);
            }
            if (time<=0) continue;
            double cost=b.damage+.8*b.knockback;
            if (b.skill==FROSTBOLT) cost=35;
            if (b.skill==SWAP) cost=24;
            if (b.skill==HOOK) cost=45;
            hazards.push_back({p,b.velocity,b.radius+BODY_R,cost,time,b.skill,b.owner});
            if (b.skill==FIREBALL) {
                // Split the observed ray at its next bounce.
                Hazard& h=hazards.back();
                Vec wall;
                for(auto& hit:physics::walls(map(),b.pos,b.velocity,b.radius,b.remaining/speed))
                    if(hit.time-delay<h.until){h.until=hit.time-delay;wall=hit.normal;}
                if(h.until<time) {
                    Vec v=b.velocity-wall*(2*dot(b.velocity,wall));
                    Vec q=p+(b.velocity-v)*h.until;
                    double begin=h.until;
                    if(begin<0) hazards.pop_back();
                    hazards.push_back({q,v,b.radius+BODY_R,cost,time,b.skill,b.owner,begin});
                }
            }
            if (b.reflected) hazards.back().skill=-1;
        }
    }
    // Find a short reachable line to a rune or safe terrain, with tangents
    // on either side of the first blocking pillar.
    Vec waypoint(Vec a, Vec b) const {
        Vec d=b-a;
        double best=1;
        const Circle* hit=nullptr;
        for (auto& w:map().walls) {
            double t=physics::contact(a-w.pos,d,w.radius+BODY_R-.008,1);
            if (t<best) { best=t;hit=&w; }
        }
        if (!hit) return b;
        Vec axis=dir(d);
        double score=INF;
        Vec target=b;
        for (double sign:{1.,-1.}) {
            Vec q=hit->pos+perp(axis)*(sign*(hit->radius+BODY_R+.38));
            double cost=len(a-q)+len(q-b);
            if (!map().open(q)) cost+=9;
            if (!map().safe(q,ring(12),now+12)) cost+=3;
            if (cost<score) { score=cost;target=q; }
        }
        return target;
    }
    Vec sanctuary(Vec p, int k) const {
        double r=pos(ring(k)-.38);
        Vec nearest=cap(p,r);
        if (map().islands.empty() || map().safe(nearest,ring(k),now+k)) return nearest;
        double best=INF;
        auto test=[&](Vec q) {
            for (auto& w:map().walls) if (norm2(q-w.pos)<sq(w.radius+BODY_R)) q=clampOpen(q);
            if (!map().safe(q,ring(k),now+k)) return;
            double val=len(q-p)+.035*len(q);
            if (val<best) { best=val;nearest=q; }
        };
        if (now+k<map().bridge_until)
            test({std::clamp(p.x,-map().bridge_length,map().bridge_length),
                  std::clamp(p.y,-map().bridge_width,map().bridge_width)});
        for (auto& c:map().islands) {
            Vec q=c.pos+cap(p-c.pos,c.radius-.24);
            for (int i=0;i<4;i++) q=c.pos+cap(cap(q,r)-c.pos,c.radius-.08);
            test(q);
            test(c.pos+cap(Vec{}-c.pos,c.radius-.01));
        }
        return nearest;
    }
    void navigation() {
        Vec p=me().pos;
        goal={};seek=0;
        Vec coast=sanctuary(p,10);
        if (!map().safe(p,ring(8),now+8) && len(coast-p)>.1) {
            goal=waypoint(p,coast);seek=6.5;
            return;
        }
        if (!obs->runes.empty()) {
            Vec r=obs->runes[0].pos;
            double dist=len(r-p), other=INF;
            for (auto& e:foes) other=std::min(other,len(e.pos-r));
            if (dist<other+4.5 && map().safe(r,ring(int(4*dist)),now+int(4*dist))) {
                goal=waypoint(p,r);
                seek=dist<other+1.5 ? 7.2 : 3.8;
                return;
            }
        }
        if (map().walls.size()>=8 && len(p)>game.map.scale*2.5) {
            goal=waypoint(p,{});seek=3.2;
        } else if (len(p)>radius*.62) {
            goal=waypoint(p,sanctuary({},18));seek=2.4;
        }
    }

    struct Plan {
        double cost=INF;
        Vec move, end, blink;
        double risk=0;
    };
    static constexpr int H=17;
    // Roll the current input forward. Replan every tick, but reward motion
    // that also leaves a viable position after the immediate dodge.
    Plan path(Vec move,int spell,Vec blink={}) const {
        Vec x=me().pos, k=me().knockback, force=pull;
        Vec steps[H+1];
        steps[0]=x;
        double score=0,risk=0;
        int windup=spell>=0 ? SKILLS[spell].windup : pos(me().cast_end-now);
        bool getting=false;
        Vec next=move;
        for (int i=0;i<H;i++) {
            if (spell==WIND_STEP && i==1) {
                x=blink; k=k*.4;steps[i]=x;
            }
            if (i>=7 && seek>1.0) next=dir(goal-x);
            double speed=i<windup ? 2.5 : 5.;
            if (norm2(k)>25) speed=1.5;
            if (me().slow_end>now+i) speed*=.30;
            double friction=map().friction(x,ring(i),game.initial_ring,now+i);
            if (i>0 && !obs->fields.empty()) {
                Vec g;double best=INF;
                for (auto& f:obs->fields) {
                    if (f.owner==game.seat || f.end_at<=now+i || now+i<immune) continue;
                    Vec delta=f.pos-x;
                    double d2=norm2(delta);
                    if (d2<sq(f.radius+BODY_R) && d2<best) { best=d2;g=delta; }
                }
                if (best==INF || i+pullTicks>=26) force={};
                else force=cap(force+dir(g)*.575,5.5);
            }
            x=slide(x,(next*speed+k+force)*DT,k);
            k=k*friction;
            steps[i+1]=x;
            bool safe=map().safe(x,ring(i),now+i);
            if (!safe && ring(i)>0) risk+=1.48-.026*i;
            if (!obs->runes.empty() && !getting && norm2(obs->runes[0].pos-x)<sq(1.35)) {
                score-=20-.52*i;getting=true;
            }
            if (i==6 || i==H-1) {
                double factor=i==6 ? .4 : .6;
                double r=len(x);
                double outside=pos(r-ring(i));
                if (!safe && !map().islands.empty()) outside=std::max(outside,len(x-sanctuary(x,i)));
                double interior=alive>2 ? .61 : .73;
                score+=factor*(r*interior+pos(r-ring(i)*.54)*1.95+outside*6.3);
                if (map().walls.size()>=8)
                    score+=factor*std::clamp(r-game.map.scale*2.,0.,4.)*1.8;
                double nearest=INF;
                if (seek>0) score+=factor*seek*len(goal-x);
                for (auto& e:foes) {
                    Vec ref=e.pos+e.forward*(i*.017)+e.kb*.21;
                    double d=len(x-ref);
                    bool main=focus<0 || focus==e.id || alive==2;
                    double keep=alive==2 ? 11.2 : 10.6;
                    nearest=std::min(nearest,d);
                    double close=pos(std::min(keep,ring(i)*1.33+1.8)-d);
                    double far=pos(d-(live(GRAVITY,20) ? 13.3 : 15.3));
                    bool cover=d<17 && !clear(x,e.pos,.3);
                    double mark=0;
                    if (alive>2 && d<17) {
                        double other=INF;
                        for(auto& v:foes) if(v.id!=e.id) other=std::min(other,len(v.pos-e.pos));
                        mark=std::clamp(other+2.-d,0.,5.);
                    }
                    score+=factor*((close*1.65+pos(6-d)*1.2+mark)*(cover ? .5 : 1.)
                       +(main ? far*(alive==2 ? 2.6 : .08) : 0));
                    if (cover) score-=factor*4.1;
                    // Exposed paths are less costly with a backstop. Estimate
                    // how far a single hit here could send us beyond safety.
                    if (map().walls.size()>=8 && i==H-1 && d<13 && !cover && radius>2) {
                        Vec knock=dir(x-ref)*9.;
                        double miss=pos(len(x+knock)-ring(i));
                        if (miss>0 && clear(x,x+knock,BODY_R))
                            score+=.10*std::min(8.,miss)*std::min(7.,13-d);
                    }
                }
                if (alive>2 && std::isfinite(nearest)) score+=factor*pos(nearest-15.2)*1.2;
                for (auto& f:obs->fields) if (f.owner!=game.seat && f.end_at>now+i)
                    score+=factor*2.6*pos(f.radius+BODY_R+.5-len(x-f.pos));
            }
        }
        if (seek==0 && !foes.empty()) {
            auto& e=foes.front();
            double nearest=e.dist;
            Vec point=e.pos;
            for (auto& f:foes) if (f.dist<nearest) { nearest=f.dist;point=f.pos; }
            Vec side=perp(dir(point-me().pos));
            score-=3.8*std::abs(dot(side,move))+1.1*strafe*dot(side,move);
            score-=.9*len(steps[6]-steps[0]);
        }
        score-=.68*dot(move,prevMove);
        for (auto& b:hazards) {
            Vec shot=b.pos, vel=b.vel;
            if (len(b.pos-me().pos)>len(b.vel)*H*DT+len(x-me().pos)+b.r+4.) continue;
            double closest=INF, when=H;
            for (int j=0;j<H && j*DT<b.until;j++) {
                Vec a=steps[j], z=steps[j+1];
                if (spell==WIND_STEP && j==0) z=a;
                if (b.skill==ARCANE_LANCE) {
                    Vec dest=a;
                    for (auto& e:foes) if (e.id!=b.owner && norm2(e.pos-shot)+1<norm2(dest-shot)) dest=e.pos;
                    vel=dir(dest-shot)*8.;
                    if (!clear(shot,shot+vel*DT,b.r-BODY_R)) break;
                }
                Vec d=shot-a, rel=vel*DT-(z-a);
                if ((j+1)*DT<b.from) { shot+=vel*DT;continue; }
                double u=std::clamp(-dot(d,rel)/(norm2(rel)+1e-10),
                  std::clamp(b.from/DT-j,0.,1.),std::clamp(b.until/DT-j,0.,1.));
                double d2=norm2(d+rel*u);
                if (d2<closest) { closest=d2;when=j+u; }
                if (d2<sq(b.r)) break;
                shot+=vel*DT;
            }
            if (closest<sq(b.r+.34)) {
                double cost=b.cost*(1-.027*when);
                if (when<windup) cost+=6;
                risk+=cost*(closest<=sq(b.r) ? 1. : .31*(b.r+.34-std::sqrt(closest))/.34);
            }
        }
        for (auto& w:obs->warnings) {
            int j=w.fire_tick-now;
            if (w.skill!=METEOR || j<0 || j>H) continue;
            double d=len(steps[j]-w.pos);
            if (d<w.radius+BODY_R+.04) {
                Vec launch=steps[j]+dir(steps[j]-w.pos)*11.;
                risk+=w.owner==game.seat ? 14 : 80-7*d+1.7*pos(len(launch)-radius);
            }
        }
        for (auto& m:obs->mines) {
            if (m.owner==game.seat || m.detonate_at<now) continue;
            double u=m.detonate_at-now;
            int j=std::clamp(int(u),0,H-1);
            Vec land=steps[j]+(steps[j+1]-steps[j])*(u-j);
            double d=len(land-m.pos);
            if (d<2.87) risk+=39-2*d+1.7*pos(len(land+dir(land-m.pos)*11.)-radius);
        }
        for (auto& f:obs->fields) if (f.owner!=game.seat && f.end_tick<=now+H && f.end_tick>=now) {
            if (len(steps[f.end_tick-now]-f.pos)<1.68) risk+=56;
        }
        if (!map().safe(x,ring(H),now+H) && ring(H)>0)
            risk+=3*len(x-sanctuary(x,H));
        return {score+risk,move,x,blink,risk};
    }
    Plan findMove(int skill) const {
        Plan best;
        auto tryDir=[&](Vec d) {
            Plan p=path(d,skill);
            if (p.cost<best.cost) best=p;
        };
        for (auto d:dirs) tryDir(d);
        if (seek>0) tryDir(dir(goal-me().pos));
        tryDir({});
        return best;
    }
    Plan jump() const {
        Plan best;
        Vec p=me().pos;
        auto tryPoint=[&](Vec a) {
            Vec q=toward(p,a,SKILLS[WIND_STEP].range);
            if (!map().open(q)) return;
            Vec move=dir(q-p);
            if (seek>0) move=dir(goal-q);
            else if (len(q)>radius*.55) move=dir(Vec{}-q);
            Plan plan=path(move,WIND_STEP,q);
            if (plan.cost<best.cost) best=plan;
        };
        for (auto d:dirs) tryPoint(p+d*4.2);
        if (!obs->runes.empty()) tryPoint(obs->runes[0].pos);
        tryPoint(sanctuary(p,8));
        return best;
    }

    struct Cast {
        double value=-INF;
        int spell=-1, target=-1;
        Vec point;
    };
    Cast attack() const {
        Cast best;
        Vec start=me().pos;
        for (auto& e:foes) {
            auto& enemy=obs->players[e.id];
            double value=.18*pos(13-e.dist)+.02*(160-enemy.hp);
            if (alive>2) value+=.07*enemy.hp+.25*pos(12-e.dist);
            bool shield=owns(e.id,SHIELD) && shieldCD[e.id]<=now+12;
            const FieldView* well=nullptr;
            for (auto& f:obs->fields) if (f.owner==game.seat && f.end_tick>now+10 &&
                 len(f.pos-e.pos)<f.radius+BODY_R+.5) well=&f;
            auto offer=[&](int spell,Vec p,double weight) {
                if (!live(spell) || (SKILLS[spell].speed>0 && norm2(p-start)<1e-8)) return;
                if (weight+value>best.value)
                    best={weight+value,spell,e.id,p};
            };
            Vec direction=e.forward*.69+e.mean*.31;
            if (live(FIRE_MINE) && e.dist<11) {
                Vec q=project(e.pos,e.kb,e.forward*.47+e.mean*.46,15);
                if (well) q=toward(well->pos,{},.85);
                else if (e.dist>8.2 && len(e.pos)>7) q=toward(e.pos,{},3.1);
                if (!obs->runes.empty() && len(e.pos-obs->runes[0].pos)<6.)
                    q=toward(obs->runes[0].pos,start,.7);
                q=toward(start,q,7);
                if (map().open(q,0) && len(q-e.pos)<5.5 &&
                    std::none_of(obs->mines.begin(),obs->mines.end(),[&](auto& m){
                        return m.owner==game.seat && (m.detonate_at>=0 || len(q-m.pos)<1.);
                    }))
                    offer(FIRE_MINE,q,18+(e.dist<6 ? 8 : 0));
            }
            if (live(GRAVITY) && (live(METEOR,9) || !live(METEOR,59))) {
                Vec q=project(e.pos,e.kb,direction,6);
                if (e.dist>10 && e.dist<17.5) q=toward(q,start,.42);
                q=toward(start,q,SKILLS[GRAVITY].range);
                if (len(q-e.pos)<3.75+len(e.kb)*.21 && e.dist<17.4) {
                    double multi=0;
                    for (auto& o:foes) if (o.id!=e.id && len(q-o.pos)<3.7) multi+=8;
                    offer(GRAVITY,q,32+multi+(live(METEOR,11) ? 6 : 0));
                }
            }
            bool synced=well && well->end_tick>=now+19;
            if (live(METEOR) && (synced || !live(GRAVITY,46) || e.dist>17.8)) {
                Vec q=project(e.pos,e.kb,e.forward*.29+e.mean*.45,20);
                if (synced) {
                    q=well->pos;
                    q+=cap(e.pos-q,1.7)*.19;
                    q=toward(q,{},.48);
                    if (len(e.kb)>9) q=project(e.pos,e.kb,e.mean*.7,18);
                }
                if (len(start-q)<19.3 && e.dist<21) {
                    double multi=0;
                    for (auto& o:foes) if (o.id!=e.id && len(q-o.pos)<4.) multi+=9;
                    offer(METEOR,q,21+multi+(synced ? 27 : 0));
                }
            }
            bool pending=false;
            for (auto& w:obs->warnings) if (w.owner==game.seat && w.skill==METEOR &&
                w.fire_tick-now>e.dist/1.15+1 && len(e.pos-w.pos)<5.5) pending=true;
            if (live(FIREBALL) && e.dist<17.5 && enemy.shield_end<=now+4 && !pending) {
                int flight=std::clamp(3+int(e.dist/1.15),3,18);
                Vec lead=project(e.pos,e.kb,direction,flight);
                if (well) lead=well->pos*.7+lead*.3;
                double weight=13+(e.dist<7 ? 7 : 0)+(enemy.hp<=12 ? 25 : 0);
                if (!clear(start,lead,.36)) weight-=8;
                if (shield) weight-=4;
                if (well && live(METEOR,12)) weight-=5;
                if (shield && e.dist<7 && enemy.hp>12) weight-=14;
                if (shield && live(GRAVITY) && live(METEOR,9) && e.dist>7 && e.dist<14 &&
                    clear(start,lead,.36)) weight+=46;
                if (weight>0) offer(FIREBALL,lead,weight);
            }
        }
        return best;
    }
    Action decide(const Observation& state) {
        obs=&state;
        now=state.tick;
        shrink=now<=160 ? 0 : std::clamp(radius-state.radius,.0125,.04);
        radius=state.radius;
        track();
        threats();
        navigation();
        bool ready=me().cast<0 && me().gcd_end<=now;
        Cast cast=ready ? attack() : Cast{};
        if (cast.target!=-1) focus=cast.target;
        Plan walk=findMove(-1);
        Action action{walk.move,-1,{}};
        if (ready && live(WIND_STEP)) {
            bool trapped=false;
            for (auto& f:obs->fields) if (f.owner!=game.seat && f.end_tick>now &&
                  norm2(me().pos-f.pos)<=sq(f.radius+BODY_R)) trapped=true;
            bool rune=!obs->runes.empty() && len(obs->runes[0].pos-me().pos)<5.45;
            if (!trapped && (walk.risk>8 || (rune && me().hp<142))) {
                Plan blink=jump();
                if (walk.risk-blink.risk>15 || walk.cost-blink.cost>(rune ? 8 : 24))
                    action={blink.move,WIND_STEP,blink.blink};
            }
        }
        if (ready && action.skill==-1 && cast.spell>=0) {
            Plan casting=findMove(cast.spell);
            if ((casting.risk<=walk.risk+3 || casting.risk<=5) &&
                (map().safe(me().pos,radius,now) || norm2(me().knockback)>42 ||
                 cast.spell==METEOR || walk.risk>25 || radius<1.)) {
                action={casting.move,cast.spell,cast.point};
                if (cast.spell==FIREBALL) {
                    Vec origin=project(me().pos,me().knockback,casting.move*2.5,3);
                    action.target=me().pos+(cast.point-origin);
                }
            }
        }
        prevMove=action.move;
        return action;
    }
};

WARLOCK_MAIN(Bot)
