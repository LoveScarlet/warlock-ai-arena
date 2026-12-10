#include <queue>
using namespace warlock;

namespace tactics {
constexpr int H = 40;
constexpr int MODELS = 6;
constexpr int PATH = 20;
constexpr int ANGLES = 32;
inline double length(Vec v) { return std::sqrt(norm2(v)); }
inline Vec normalized(Vec v) { double l=length(v); return l>1e-9 ? v/l : Vec{}; }
inline Vec perp(Vec v) { return {-v.y,v.x}; }
inline double clamp(double v,double a,double b) { return std::clamp(v,a,b); }
inline double sq(double x) { return x*x; }
inline double nearSegment2(Vec p, Vec a, Vec b) {
    Vec ab=b-a;
    return norm2(p-(a+ab*clamp(dot(p-a,ab)/std::max(1e-10,norm2(ab)),0,1)));
}
struct Forecast {
    std::array<std::array<Vec,H+1>,MODELS> model{};
    std::array<std::array<double,MODELS>,3> weight{};
};
struct Memory {
    std::array<Vec,64> inputs{};
    std::array<Vec,64> positions{};
    std::array<std::array<std::array<Vec,MODELS>,3>,64> past{};
    std::array<std::array<double,MODELS>,3> loss{};
    std::array<int,SKILL_COUNT> next{};
    int last=-1;
    Forecast future;
};
struct Hazard {
    Vec a,b;
    double radius,severity;
    int id;
};
struct Cast { double score=0; int skill=-1; Vec at; };

class Bot {
public:
    struct Style {
        double center=1., spacing=1., rune=1., drive=1., surprise=1., late=1., hunt=1.;
    };
    Style style;
    GameInfo info;
    Build loadout;
    Build choose_build(const GameInfo&) { return {GRAVITY,METEOR,WIND_STEP}; }
    void init(const GameInfo& gi) {
        info=gi;
        loadout=gi.builds[gi.seat];
        for(int i=0;i<ANGLES;++i) dirs[i]=rotate({1,0},2*PI*i/ANGLES);
    }
private:
    std::array<Vec,ANGLES> dirs;
    std::array<Memory,MAX_PLAYERS> mem;
    std::array<std::vector<Hazard>,PATH> hazards;
    std::vector<int> enemies;
    const Obs* state=nullptr;
    Vec previous{}, home{}, chosenMove{};
    std::array<Vec,64> myPos{},myVel{};
    std::array<int,MAX_PLAYERS> castSince{}, lastCastSample{};
    std::array<double,MAX_PLAYERS> rangePref{};
    std::array<std::array<Vec,PATH>,MAX_PLAYERS> foePath{};
    std::array<std::array<double,4>,MAX_PLAYERS> leadError{};
    std::map<int,int> seen;
    struct Incoming {Vec start,aim; int skill,age; double confidence;};
    std::vector<Incoming> incoming;
    double runeReward=1, relativeSpace=1;
    struct EscapeMap {
        int n=0, lastTick=-200; double cell=.72, origin=0,radius=-100;
        bool bridge=false,usable=false;
        std::vector<unsigned char> open;
        std::vector<float> dist;
        Vec point(int id) const {return {origin+(id%n)*cell,origin+(id/n)*cell};}
        double distance(Vec p) const {
            if(!usable) return 0;
            int x=std::clamp(int(std::lround((p.x-origin)/cell)),0,n-1);
            int y=std::clamp(int(std::lround((p.y-origin)/cell)),0,n-1);
            double shortest=1e4;
            for(int j=std::max(0,y-1);j<=std::min(n-1,y+1);++j)
                for(int i=std::max(0,x-1);i<=std::min(n-1,x+1);++i) {
                    int id=j*n+i;
                    if(open[id]) shortest=std::min(shortest,dist[id]+length(p-point(id)));
                }
            return std::min(60.,shortest);
        }
    } escape;
    double recovery=0;
    bool allLava=false,healthLead=false;
    struct AreaCast {int seat,tick,skill;Vec center,lead;};
    std::vector<AreaCast> areas;
    void updateEscape() {
        auto& g=escape;
        bool bridge=state->tick+16<info.map.bridge_until;
        double r=std::max(.0,state->radius-shrink*20.);
        if(!g.n){
            int half=int(std::ceil((info.initial_ring+6.)/g.cell));
            g.n=2*half+1;g.origin=-half*g.cell;g.open.resize(g.n*g.n);
            for(int id=0;id<g.n*g.n;++id) g.open[id]=info.map.open(g.point(id),BODY_R+.03);
        }
        if(g.lastTick>=0&&g.bridge==bridge&&std::abs(g.radius-r)<.46&&state->tick-g.lastTick<72) return;
        g.lastTick=state->tick;g.bridge=bridge;g.radius=r;
        using Node=std::pair<float,int>;
        std::priority_queue<Node,std::vector<Node>,std::greater<Node>> q;
        int size=g.n*g.n;g.dist.assign(size,1e4f);std::vector<float> margin(size,-100),penalty(size,1.);
        double maxMargin=-100;
        for(int i=0;i<size;++i) if(g.open[i]) {
            margin[i]=float(depth(g.point(i),r,state->tick+16));
            maxMargin=std::max(maxMargin,double(margin[i]));
        }
        double level=std::min(1.60,maxMargin-.08);
        for(int i=0;i<size;++i) if(g.open[i]) {
            penalty[i]=margin[i]<0?1.65f:1.f;
            if(margin[i]>=level){g.dist[i]=0;q.emplace(0.f,i);}
        }
        g.usable=!q.empty();
        while(!q.empty()) {
            auto [cost,id]=q.top();q.pop();if(cost!=g.dist[id]) continue;
            int x=id%g.n,y=id/g.n;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if((dx==0&&dy==0)||x+dx<0||x+dx>=g.n||y+dy<0||y+dy>=g.n) continue;
                int next=id+dx+dy*g.n;
                if(!g.open[next] || (dx&&dy&&(!g.open[id+dx]||!g.open[id+dy*g.n])))continue;
                float v=cost+float((dx&&dy?1.4142:1.)*g.cell*(penalty[id]+penalty[next])*.5);
                if(v<g.dist[next]){g.dist[next]=v;q.emplace(v,next);}
            }
        }
    }
    int focus=-1;
    double shrink=.02, lastRing=-1;
    bool has(int id,int s) const {
        const auto& b=info.builds[id];
        return std::find(b.begin(),b.end(),s)!=b.end();
    }
    // Approximate the signed depth in the intersection of the ring with the island union.
    double depth(Vec p, double radius, int tick) const {
        double d=radius-length(p);
        if(info.map.islands.empty()) return d;
        double land=-1e6;
        for(const auto& c:info.map.islands) land=std::max(land,c.radius-length(p-c.pos));
        if(tick<info.map.bridge_until) {
            const double x=std::abs(p.x)-info.map.bridge_length, y=std::abs(p.y)-info.map.bridge_width;
            double edge=-length({std::max(x,0.),std::max(y,0.)})-std::min(std::max(x,y),0.);
            land=std::max(land,edge);
        }
        return std::min(d,land);
    }
    // Slide a short displacement along circles, projecting residual velocity onto the tangent.
    Vec travel(Vec p,Vec delta,Vec& impulse) const {
        Vec q=p+delta;
        double b=info.map.bound-BODY_R;
        q.x=clamp(q.x,-b,b); q.y=clamp(q.y,-b,b);
        for(const auto& w:info.map.walls) {
            Vec off=q-w.pos;
            double r=w.radius+BODY_R+.00001;
            if(norm2(off)>=r*r) continue;
            Vec normal=normalized(off);
            if(norm2(normal)<.1) normal=normalized(p-w.pos);
            q=w.pos+normal*r;
            impulse=physics::along_wall(impulse,normal);
        }
        return q;
    }
    double friction(Vec p) const {
        return info.map.friction(p,state->radius,info.initial_ring,state->tick);
    }
    int bucket(int ticks) const { return ticks<=10?0:(ticks<=20?1:2); }
    void forecast(const PlayerView& e) {
        auto& m=mem[e.seat];
        int t=e.sample_tick, gap=state->tick-t;
        Vec input=limit(e.velocity-e.knockback,RUN_V);
        m.inputs[t%64]=input; m.positions[t%64]=e.pos;
        const std::array<int,3> check={8,16,27};
        if(t!=m.last) {
            for(int h=0;h<3;++h) if(t>=check[h]) {
                auto& pred=m.past[(t-check[h])%64][h];
                for(int k=0;k<MODELS;++k) {
                    double err=std::min(10.,length(pred[k]-e.pos));
                    m.loss[h][k]=.962*m.loss[h][k]+.038*err;
                }
            }
        }
        m.last=t;
        Vec mean{}; int samples=std::min(t+1,9);
        for(int j=0;j<samples;++j) mean+=m.inputs[(t-j)%64];
        mean=mean/samples;
        Vec older=m.inputs[(t-std::min(t,5))%64];
        double turn=clamp(std::atan2(dot(input,perp(older)),dot(input,older))*.2,-.105,.105);
        if(length(input)<1||length(older)<1) turn=0;
        std::array<double,MODELS> prior{.29,.16,.18,.17,.10,.10};
        for(int h=0;h<3;++h) {
            double sum=0;
            for(int k=0;k<MODELS;++k) {
                double w=prior[k]*std::exp(-m.loss[h][k]*(h==0?2.8:h==1?1.8:1.35));
                m.future.weight[h][k]=w; sum+=w;
            }
            for(auto& w:m.future.weight[h]) w/=sum;
        }
        for(int k=0;k<MODELS;++k) {
            Vec pos=e.pos, kb=e.knockback, steer=input, pull{};
            if(norm2(kb)>25||e.cast>=0||e.slow_end>t) steer=normalized(input)*RUN_V;
            double damp=1;
            Vec rotated=steer;
            for(int j=0;j<=H+gap;++j) {
                for(int h=0;h<3;++h) if(j==check[h]) m.past[t%64][h][k]=pos;
                if(j>=gap) m.future.model[k][j-gap]=pos;
                if(j==H+gap) break;
                Vec v=steer;
                if(k==1) {v=mean*damp;damp*=.935;}
                if(k==2) {v=rotated;rotated=rotate(rotated,turn);}
                if(k==3) {
                    Vec go=normalized(home-pos);
                    if(!state->runes.empty()) go=normalized(state->runes.front().pos-pos);
                    double u=clamp(j/18.,0,.8); v=steer*(1-u)+go*(RUN_V*u);
                }
                if(k==4) v=steer*(j<6?1.:j<13?0.:-.75);
                if(k==5) v=Vec{};
                double rate=norm2(kb)>25?.30:1.;
                if(e.slow_end>t+j) rate*=.30;
                if(e.cast>=0&&j<2) rate=std::min(rate,.50);
                Vec force{};
                for(const auto& f:state->fields) if(f.owner!=e.seat&&f.end_tick>t+j&&norm2(f.pos-pos)<sq(f.radius+BODY_R)) {force=normalized(f.pos-pos)*11.5;break;}
                if(norm2(force)>.1) pull=limit(pull+force*DT,5.5); else pull={};
                double drag=friction(pos);
                pos=travel(pos,(v*rate+kb+pull)*DT,kb); kb=kb*drag;
            }
        }
    }
    Vec expected(int id,int t) const {
        t=std::clamp(t,0,H);
        const auto& f=mem[id].future; Vec p;
        for(int k=0;k<MODELS;++k) p+=f.model[k][t]*f.weight[bucket(t+DELAY)][k];
        return p;
    }
    bool ready(int s) const {
        return has(info.seat,s)&&state->self().cd_end[s]<=state->tick;
    }
    double rayLength(Vec p,Vec unitDir,double radius,double range) const {
        for(const auto& w:info.map.walls) {
            Vec off=p-w.pos;
            const double r=w.radius+radius;
            if(norm2(off)<=r*r && dot(off,unitDir)>=0) continue;
            range=std::min(range,physics::contact(off,unitDir,r,range));
        }
        return range;
    }
    void makeHazards() {
        for(auto& layer:hazards) layer.clear();
        int tick=state->tick;
        const auto& me=state->self();
        for(int id:enemies) {
            const auto& e=state->players[id];
            if(e.cast<0) lastCastSample[id]=-1;
            else if(lastCastSample[id]<0||e.sample_tick==0) {
                castSince[id]=e.sample_tick;lastCastSample[id]=e.sample_tick;
                int start=e.sample_tick;
                Vec src=e.pos;
                int modelTick=std::max(0,start-DELAY);
                Vec p=myPos[modelTick%64],v=myVel[modelTick%64];
                double dist=length(src-p);
                for(int s:{METEOR,GRAVITY}) if(has(id,s)&&mem[id].next[s]<=start && dist<19) {
                    Vec lead=p+limit(v*(s==METEOR?.95:.57),s==METEOR?4.6:2.7);
                    areas.push_back({id,start,s,p,lead});
                }
                // A new hostile windup is visible before its projectile. Consider likely locked angles.
                for(int s:info.builds[id]) {
                    if((!SKILLS[s].power&&s!=LIGHTNING&&s!=RUSH)||mem[id].next[s]>start+2||s==ARCANE_LANCE) continue;
                    double lead=.05*(DELAY+SKILLS[s].windup)+(s==LIGHTNING?.30:dist/std::max(1.,SKILLS[s].speed));
                    int model=0;
                    for(int k=1;k<4;++k) if(leadError[id][k]<leadError[id][model]) model=k;
                    double factor=(model==0?.75:model==1?0.:model==2?1.15:.38);
                    Vec aim=normalized(p+limit(v*lead*factor,7.)-src);
                    incoming.push_back({src,aim,s,start,.60});
                }
            }
        }
        for(const auto& w:state->warnings) if(w.owner!=me.seat&&w.skill==METEOR)
            mem[w.owner].next[METEOR]=w.fire_tick-23+SKILLS[METEOR].cooldown;
        for(const auto& f:state->fields) if(f.owner!=me.seat)
            mem[f.owner].next[GRAVITY]=f.end_tick-49+SKILLS[GRAVITY].cooldown;
        areas.erase(std::remove_if(areas.begin(),areas.end(),[&](const AreaCast& c) {
            return tick-c.tick>(c.skill==METEOR?18:11) || mem[c.seat].next[c.skill]>c.tick+10;
        }),areas.end());
        incoming.erase(std::remove_if(incoming.begin(),incoming.end(),[&](const Incoming& a){return tick-a.age>20;}),incoming.end());
        for(const auto& a:incoming) {
            const auto& s=SKILLS[a.skill];
            int age=tick-a.age-s.windup;
            if(age>=DELAY+1&&a.skill!=LIGHTNING&&a.skill!=RUSH) continue;
            double ray=s.range;
            if(a.skill!=MAGMA_ORB) ray=rayLength(a.start,a.aim,s.radius,s.range);
            for(int j=0;j<PATH;++j) {
                int time=age+j;
                if(a.skill==LIGHTNING) {
                    if(time==6) hazards[j].push_back({a.start,a.start+a.aim*ray,.92,19,-1});
                    continue;
                }
                double d=time*DT*s.speed;
                if(time<0||d>ray) continue;
                double end=std::min(ray,d+s.speed*DT);
                hazards[j].push_back({a.start+a.aim*d,a.start+a.aim*end,s.radius+.57,(s.damage+.65*s.knockback)*a.confidence,-1});
            }
        }
        for(const auto& b:state->projectiles) {
            if(info.teams[b.owner]==me.team) continue;
            if(b.skill==BOOMERANG&&length(b.velocity)<15) continue;
            auto& cd=mem[b.owner].next[b.skill];
            if(!b.reflected) {
                int age=std::max(0,int((SKILLS[b.skill].range-b.remaining)/std::max(1.,SKILLS[b.skill].speed)/DT+.5));
                int start=b.sample_tick-1-age-SKILLS[b.skill].windup;
                cd=std::max(cd,start+SKILLS[b.skill].cooldown);
                if(!seen.count(b.id)&&age<=2&&start>=0&&b.skill!=ARCANE_LANCE) {
                    seen.emplace(b.id,start);
                    Vec dir=normalized(b.velocity),src=b.pos-dir*SKILLS[b.skill].speed*DT*(age+1);
                    int old=std::max(0,start-DELAY);
                    Vec p=myPos[old%64],v=myVel[old%64];
                    double d=length(p-src);
                    double lead=(DELAY+SKILLS[b.skill].windup)*DT+d/SKILLS[b.skill].speed;
                    const double factors[]={.75,0.,1.15,.38};
                    for(int k=0;k<4;++k) {
                        Vec offset=p+limit(v*(lead*factors[k]),7.)-src;
                        double miss=length(offset-dir*dot(offset,dir));
                        leadError[b.owner][k]=.84*leadError[b.owner][k]+.16*std::min(5.,miss);
                    }
                }
            }
            Vec p=b.pos,v=b.velocity;
            double left=b.remaining;
            for(int j=b.sample_tick-tick;j<PATH && left>.001;++j) {
                if(b.skill==ARCANE_LANCE&&!b.reflected) {
                    Vec dest=me.pos+previous*(RUN_V*DT*std::max(0,j));
                    double closest=norm2(dest-p);
                    for(int e:enemies) if(e!=b.owner) {
                        Vec ep=expected(e,std::max(j,0));
                        if(norm2(ep-p)<closest){closest=norm2(ep-p);dest=ep;}
                    }
                    v=normalized(dest-p)*SKILLS[b.skill].speed;
                }
                double speed=length(v); if(speed<.01) break;
                Vec dir=v/speed; double step=std::min(left,speed*DT);
                Vec end=p+dir*step; Vec normal{}; double stop=step+.01;
                if(b.skill!=MAGMA_ORB) for(auto& w:info.map.walls) {
                    const Vec off=p-w.pos; double r=w.radius+b.radius;
                    if(norm2(off)<=r*r+EPS&&dot(off,dir)>=0) continue;
                    double c=physics::contact(off,dir,r,step);
                    if(c<stop){stop=c;normal=normalized(off+dir*c);}
                }
                bool wall=stop<=step;
                if(wall) end=p+dir*stop;
                double severity=.9*b.damage+.62*b.knockback;
                if(b.skill==HOOK||b.skill==FROSTBOLT) severity+=15;
                if(b.skill==SWAP) severity+=10;
                if(j>=0&&norm2(p-me.pos)<sq(18.0+j*.3))
                    hazards[j].push_back({p,end,b.radius+BODY_R+.06,severity,b.id});
                if((wall||left<=step+EPS)&&b.skill==FROSTBOLT&&j>=0)
                    hazards[j].push_back({end,end,2.2+BODY_R,severity,b.id});
                left-=step;
                if(wall) {
                    if(b.skill!=FIREBALL) break;
                    v=(v-normal*(2*dot(v,normal)));
                    p=end+normal*.0001+normalized(v)*(step-stop);
                } else p=end;
            }
        }
    }
    Vec findHome() const {
        const auto& me=state->self();
        Vec best{}; double value=-1e20;
        auto consider=[&](Vec p) {
            if(!info.map.open(p)) return;
            double d=depth(p,std::max(0.,state->radius-.45),state->tick+20);
            double v=1.05*std::min(d,4.5)+.25*d-.14*length(p)-.075*length(p-me.pos);
            if(v>value){value=v;best=p;}
        };
        consider({});
        for(auto& c:info.map.islands) {
            consider(c.pos);
            for(int j=1;j<=8;++j) consider(c.pos*(1-j/8.));
        }
        if(value<-1) for(int i=0;i<ANGLES;i+=2) for(double r:{1.,2.5,5.,8.}) consider(dirs[i]*r);
        return best;
    }
    double hazardCost(Vec a,Vec b,int j,bool armor) const {
        double cost=0;
        for(const auto& h:hazards[j]) {
            Vec start=h.a-a, delta=(h.b-b)-start;
            double u=clamp(-dot(start,delta)/std::max(1e-12,norm2(delta)),0,1);
            double dist=length(start+delta*u);
            double close=h.radius-dist;
            if(close<-.70) continue;
            double risk=close>=0 ? 1+.25*std::min(.5,close):
                                  .55*sq(1+close/.70);
            cost=std::max(cost,h.severity*risk*(armor?.52:1.));
        }
        return cost;
    }
    double terrainScore(Vec p,int j) const {
        double r=std::max(.0,state->radius-shrink*j);
        double d=depth(p,r,state->tick+j);
        return -2.15*std::max(0.,2.8-d)-4.1*std::max(0.,.25-d)
               -style.center*(.45*length(p-home)+.34*length(p))
               -style.late*2.7*std::max(0.,.6-d)
               - .75*std::max(0.,std::min(8.,r*.60)-d);
    }
    double positional(Vec p,int j) const {
        if(allLava) {
            double nearest=1e5;
            for(int e:enemies) nearest=std::min(nearest,length(p-foePath[e][std::min(j,PATH-1)]));
            return healthLead?1.6*std::min(nearest,25.):-std::abs(nearest-5.);
        }
        double v=terrainScore(p,j);
        if(recovery>0) v-=recovery*escape.distance(p);
        for(const auto& a:areas) {
            int active=a.tick+(a.skill==METEOR?23:7);
            int delta=state->tick+j-active;
            if(std::abs(delta)>(a.skill==METEOR?7:8)) continue;
            double radi=a.skill==METEOR?3.8:4.5;
            double d=std::min(length(p-a.center)+.6,length(p-a.lead));
            v-=clamp(radi-d,0.,radi)*(a.skill==METEOR?1.60:1.1);
        }
        const auto& me=state->self();
        for(int e:enemies) {
            auto& q=state->players[e];
            Vec ep=foePath[e][std::min(j,PATH-1)];
            double dist=length(ep-p);
            double safeRange=rangePref[e]*style.spacing;
            double close=std::max(0.,safeRange-dist);
            v-=close*(enemies.size()>1?2.45*relativeSpace:1.55);
            if(e==focus && enemies.size()==1) v-=style.drive*1.24*std::max(0.,dist-safeRange-2.6);
            Vec attackDir=normalized(p-ep);
            if(dist<18.5) {
                double push=has(e,MAGMA_ORB)?15.5:11.6;
                if(has(e,SHOCKWAVE)&&dist<4.8) push=17;
                Vec dest=p+attackDir*push;
                double impact=rayLength(p,attackDir,BODY_R,push);
                if(impact<push) dest=p+attackDir*impact;
                double landing=depth(dest,state->radius,state->tick+18);
                v-=.95*std::min(10.,std::max(0.,.5-landing))*clamp((20-dist)/10,.35,1.);
                if(enemies.size()>1) {
                    double nearby=1e6;
                    for(int other:enemies) if(other!=e) nearby=std::min(nearby,length(foePath[other][std::min(j,PATH-1)]-ep));
                    v-=style.hunt*.88*relativeSpace*std::max(0.,std::min(nearby+1.,15.)-dist);
                }
            }
            if(q.hp<25&&e==focus&&dist>11) v-=.22*std::min(dist-11,7.);
        }
        if(!state->runes.empty()) {
            double missing=MAX_HP-me.hp;
            double dist=length(p-state->runes[0].pos);
            v-=style.rune*runeReward*std::min(30.,dist)*(1.55+std::min(30.,missing)*.055);
        }
        return v;
    }
    struct Route {double score; double danger; Vec end;};
    Route route(Vec dir,Vec at,Vec kb,int start=0) const {
        const auto& me=state->self();
        double score=0, incurred=0,peak=0, extras=0;
        double f=friction(at); Vec pull{};
        int tick=state->tick;
        for(int j=0;j<PATH;++j) {
            double speed=norm2(kb)>25?RUN_V*.30:RUN_V;
            if(tick+j<me.slow_end) speed*=.30;
            if(me.cast>=0&&me.cast!=FIRE_BARRAGE&&tick+j<me.cast_end) speed=std::min(speed,2.5);
            Vec vel=dir*speed+kb, from=at;
            for(const auto& field:state->fields) if(field.owner!=me.seat&&tick+j<field.end_tick) {
                if(norm2(at-field.pos)<sq(field.radius+BODY_R)) {
                    pull=limit(pull+normalized(field.pos-at)*.575,5.5);
                    vel+=pull; extras+=.30;
                    if(tick+j+1==field.end_tick&&norm2(at-field.pos)<sq(1.75)) extras+=25;
                }else pull={};
            }
            at=travel(at,vel*DT,kb); kb=kb*f;
            double hazard=hazardCost(from,at,j,me.armor_end>tick+j);
            for(const auto& w:state->warnings) if(w.skill==METEOR && w.fire_tick==tick+j) {
                double d=length(from-w.pos);
                if(d<3.45) hazard+= (w.owner==me.seat?17:70)*clamp((3.45-d)*2,0,1);
            }
            for(const auto& m:state->mines) if(m.owner!=me.seat&&m.detonate_at>=tick+j&&m.detonate_at<tick+j+1.001&&norm2(at-m.pos)<sq(2.9)) hazard+=44;
            if(j>=start&&me.shield_end<=tick+j) {
                hazard*=1.-.023*j; peak=std::max(peak,hazard); incurred+=hazard*.14;
            }
            if(j==5||j==12||j==PATH-1) {
                double weight=j==5?.22:(j==12?.33:.45);
                score+=weight*positional(at,j+1); f=friction(at);
            }
        }
        return {score-peak-incurred-extras,peak+incurred+extras,at};
    }
    Vec movement(Route& bestRoute) {
        const auto& me=state->self();
        Vec best{}; bestRoute.score=-1e20;
        Vec toward=normalized(expected(focus,0)-me.pos);
        int phase=(state->tick+info.seat*23)/15;
        double orbit=(phase%2?1.:-1.);
        for(int i=0;i<=ANGLES;++i) {
            Vec d=i==ANGLES?Vec{}:dirs[i];
            Route r=route(d,me.pos,me.knockback);
            double style=.36*dot(previous,d)+.8*orbit*dot(perp(toward),d);
            style+=1.0*std::abs(dot(perp(toward),d));
            int old=std::max(0,state->tick-DELAY-3);
            Vec p=myPos[old%64], v=myVel[old%64];
            Vec extrap=p+limit(v*.70,4.5);
            double surprise=length(r.end-extrap);
            style+=this->style.surprise*.55*std::min(surprise,6.);
            if(i==ANGLES) style-=.6;
            r.score+=style;
            if(r.score>bestRoute.score){best=d;bestRoute=r;}
        }
        return best;
    }
    // Blend unobstructed paths with futures in which an already airborne allied shot connects.
    void anticipate(int target) {
        auto& f=mem[target].future;
        const auto& foe=state->players[target];
        for(int k: {0,2,3}) {
            auto& path=f.model[k];
            int earliest=H;Vec impulse{};
            for(auto& b:state->projectiles) {
                if(b.owner!=info.seat || b.knockback<1.0 || b.skill==SWAP ||
                   (b.skill==BOOMERANG&&length(b.velocity)<14.)) continue;
                Vec p=b.pos,v=b.velocity; double left=b.remaining;
                for(int j=0;j<std::min(earliest,19)&&left>EPS;++j) {
                    if(b.skill==ARCANE_LANCE && !b.reflected) {
                        Vec q=path[j];double nearest=norm2(p-q);
                        for(int e:enemies) if(e!=target) {
                            Vec other=mem[e].future.model[k][j];
                            if(norm2(other-p)<nearest){q=other;nearest=norm2(other-p);}
                        }
                        v=normalized(q-p)*8.;
                    }
                    double step=std::min(left,length(v)*DT);if(step<.001) break;
                    Vec direction=normalized(v);
                    double clear=b.skill==MAGMA_ORB?step:rayLength(p,direction,b.radius,step);
                    Vec end=p+direction*clear;
                    double miss=nearSegment2({},path[j]-p,path[j+1]-end);
                    if(miss<sq(BODY_R+b.radius-.05)&&foe.shield_end<=state->tick+j) {
                        earliest=j+1;impulse=direction*(b.knockback*(foe.armor_end>state->tick+j?.5:1.));
                        if(b.skill==HOOK) impulse=normalized(state->self().pos-path[j])*b.knockback;
                        break;
                    }
                    if(clear<step-EPS) break;
                    p=end;left-=step;
                }
            }
            if(earliest>=H) continue;
            Vec pos=path[earliest],last=pos, kb=impulse;
            for(int j=earliest+1;j<=H;++j) {
                Vec original=path[j];double drag=friction(pos);
                Vec voluntary=(original-last)*(norm2(kb)>25?.30:1.);
                pos=travel(pos,voluntary+kb*DT,kb);kb=kb*drag;
                path[j]=pos; last=original;
            }
        }
    }
    Cast meteor(int id) const {
        const auto& me=state->self();const auto& f=mem[id].future;
        const int h=23,seenAt=17;Vec center=expected(id,20);
        if(length(center-me.pos)>22) return {};
        Cast best;
        for(int c=0;c<MODELS+13;++c) {
            Vec aim=center;
            if(c<MODELS) aim=(f.model[c][h]+f.model[c][seenAt])*0.5;
            else if(c<MODELS+8) aim+=dirs[(c-MODELS)*4]*1.25;
            else if(c==MODELS+8) aim=expected(id,seenAt);
            else if(c==MODELS+9) aim=expected(id,h);
            else if(c==MODELS+10 && !state->runes.empty()) aim=state->runes.front().pos;
            else if(c==MODELS+11 && enemies.size()>1) {
                double nearest=1e9;for(int e:enemies)if(e!=id) {
                    Vec p=expected(e,20);if(norm2(p-center)<nearest){nearest=norm2(p-center);aim=(p+center)*.5;}
                }
            } else if(c==MODELS+12) aim=center-normalized(center-home)*1.8;
            aim=me.pos+limit(aim-me.pos,17.);
            double total=0;
            for(int e:enemies) {
                auto& g=mem[e].future;
                if(length(expected(e,20)-aim)>10.) continue;
                double value=0;
                for(int k=0;k<MODELS;++k) {
                    Vec actual=g.model[k][h],warn=g.model[k][seenAt];
                    Vec escape=normalized(warn-aim);
                    if(length(escape)<.1) escape=normalized(actual-aim);
                    Vec drag=state->players[e].knockback*.09;
                    Vec evade=travel(warn,escape*1.45+drag,drag);
                    for(int branch=0;branch<2;++branch) {
                        double react=state->players[e].slow_end>state->tick+seenAt?.25:.58;
                        Vec p=branch?evade:actual;
                        double dist=length(p-aim);
                        double chance=clamp((3.28-dist)/.72,0.,1.);
                        if(chance<=0) continue;
                        double fall=1.-.35*std::min(1.,dist/2.5);
                        double push=pushValue(p,normalized(p-aim),46.*fall);
                        value+=g.weight[2][k]*(branch?react:1.-react)*chance*
                               (40.*fall+push+6.);
                    }
                }
                if(state->players[e].armor_end>state->tick+h) value*=.6;
                if(e==focus&&enemies.size()>1)value*=1.06;
                total+=value;
            }
            Vec future=me.pos+chosenMove*3.8+me.knockback*.24;
            if(length(future-aim)<3.6)total-=me.hp<18?42.:7.;
            if(state->tick<6)total*=.33;
            if(total>best.score)best={total,METEOR,aim};
        }
        return best;
    }
    double launchOriginTime(int skill) const {return SKILLS[skill].windup*DT;}
    Vec origin(int s) const {
        const auto& me=state->self(); Vec kb=me.knockback;
        return travel(me.pos,(chosenMove*(norm2(kb)>25?1.5:2.5)+kb*.86)*launchOriginTime(s),kb);
    }
    double pushValue(Vec p,Vec dir,double impulse) const {
        double a=depth(p,state->radius,state->tick+10);
        Vec kb=dir*impulse, end=p;
        for(int j=0;j<9;++j){end=travel(end,kb*(2*DT),kb);kb=kb*.78;}
        double b=depth(end,state->radius,state->tick+25);
        return clamp((std::max(0.,1.6-b)-std::max(0.,.8-a))*4.4,-22.,66.);
    }
    Cast lance() const {
        const auto& me=state->self();
        const auto& f=mem[focus].future;
        Vec launch=origin(ARCANE_LANCE);
        double score=0.;
        for(int k=0;k<MODELS;++k) {
            Vec p=launch;
            double weight=f.weight[1][k];
            for(int j=5;j<35;++j) {
                int nearest=-1;double near=1e10;
                for(int id:enemies) {
                    double dist=norm2(mem[id].future.model[k][j]-p);
                    if(dist<near){near=dist;nearest=id;}
                }
                if(nearest<0) break;
                Vec q=mem[nearest].future.model[k][j],next=mem[nearest].future.model[k][j+1];
                Vec dir=normalized(q-p);
                double step=rayLength(p,dir,SKILLS[ARCANE_LANCE].radius,8*DT);
                Vec end=p+dir*step;
                if(nearSegment2({},q-p,next-end)<sq(.74)) {
                    double value=22.+pushValue(next,dir,28)+4.3;
                    if(state->players[nearest].shield_end>state->tick+j) value*=.08;
                    else if(has(nearest,SHIELD)&&j>9) value*=.81;
                    score+=weight*value*(1.-.009*(j-5));
                    break;
                }
                if(step<8*DT-EPS) break;
                p=end;
            }
        }
        return {score,ARCANE_LANCE,me.pos+normalized(expected(focus,5)-me.pos)*12.};
    }
    Cast attack(int skill,int id) const {
        if(skill==METEOR) return meteor(id);
        const auto& f=mem[id].future;
        const auto& me=state->self(); auto& sk=SKILLS[skill];
        int tick=state->tick;
        Vec launch=origin(skill), central=expected(id,10);
        bool area=skill==METEOR||skill==GRAVITY||skill==FIRE_MINE;
        double flight=skill==LIGHTNING?9:skill==METEOR?23:skill==GRAVITY?11:
                      skill==FIRE_MINE?15:sk.windup+length(central-launch)/std::max(1.,sk.speed)/DT;
        int h=std::clamp(int(flight+.5),0,H); central=expected(id,h);
        if(!area&&sk.speed>0) {
            h=std::clamp(int(sk.windup+length(central-launch)/sk.speed/DT+.5),1,H);
            central=expected(id,h);
        }
        if(length(central-launch)>sk.range+(area?sk.radius+3.:2.7)) return {};
        Cast best;
        for(int candidate=-1;candidate<MODELS+4;++candidate) {
            Vec aim=central;
            if(candidate>=0&&candidate<MODELS) aim=f.model[candidate][h];
            if(candidate>=MODELS) {
                Vec radial=normalized(central);
                const Vec shift=candidate==MODELS?radial*-1.:candidate==MODELS+1?radial:
                                candidate==MODELS+2?perp(radial):perp(radial)*-1.;
                aim+=shift*(area?1.35:.58);
            }
            Vec dir=normalized(aim-launch);
            if(norm2(dir)<.1) dir=normalized(central-me.pos);
            Vec center=me.pos+limit(aim-me.pos,sk.range);
            if(skill==FIRE_MINE&&!info.map.open(center,0)) continue;
            double ray=sk.range;
            if(!area&&skill!=MAGMA_ORB) ray=rayLength(launch,dir,skill==LIGHTNING?0:sk.radius,ray);
            double total=0;
            for(int e:enemies) {
                if(e!=id&&!area&&skill!=LIGHTNING) continue;
                auto& foe=state->players[e]; auto& g=mem[e].future;
                Vec mean=expected(e,h);
                if(e!=id&&area&&length(mean-center)>9) continue;
                double prob=0, weightedDamage=0;
                for(int k=0;k<MODELS;++k) {
                    Vec loc=g.model[k][h];
                    double d;
                    if(area) d=length(loc-center);
                    else {
                        const double along=dot(loc-launch,dir);
                        if(along<-.5||along>ray+.55) continue;
                        if(sk.speed>0) {
                            int step=std::clamp(int(sk.windup+along/sk.speed/DT+.5),1,H);
                            loc=g.model[k][step];
                        }
                        d=std::sqrt(nearSegment2(loc,launch,launch+dir*ray));
                    }
                    double r=sk.radius+BODY_R;
                    if(skill==FIRE_MINE) r=1.7;
                    if(skill==FIRE_BARRAGE) r+=.085*length(loc-launch);
                    double blur=area?.85:.30+.019*h;
                    double p=clamp(.5+(r-d)/(2*blur),0.,1.);
                    double w=g.weight[bucket(h+DELAY)][k];
                    prob+=p*w;
                    weightedDamage+=p*w*(skill==METEOR?1.-.35*std::min(1.,d/2.5):1.);
                }
                if(prob<.001) continue;
                Vec push=area?normalized(mean-center):dir;
                if(skill==HOOK) push=dir*-1;
                double impulse=sk.knockback;
                if(skill==GRAVITY) impulse=0;
                double value=weightedDamage*sk.damage+prob*(pushValue(mean,push,impulse)+.17*impulse);
                if(skill==GRAVITY) {
                    value=prob*(25+(ready(METEOR)||me.cd_end[METEOR]<tick+35?14:0)
                                +std::max(0.,3.5-depth(center,state->radius,tick))*1.25);
                    for(const auto& q:state->fields) if(q.owner==me.seat&&norm2(q.pos-center)<16) value*=.70;
                }
                if(skill==FROSTBOLT) value+=prob*15;
                if(skill==HOOK) value+=prob*10;
                if(skill==FIRE_BARRAGE) value*=1.55;
                if(skill==FIRE_MINE) value*=.83;
                if(foe.armor_end>tick+h) value*=.58;
                if(foe.shield_end>tick+h) value*=sk.power?.05:.69;
                if(sk.power&&has(e,SHIELD)&&h>DELAY+4&&foe.shield_end<=tick) value*=.82;
                if(foe.hp<=sk.damage+1) value*=1.2;
                if(enemies.size()>1&&e==focus) value*=1.10;
                total+=value;
            }
            if(skill==METEOR) {
                Vec own=me.pos+chosenMove*(DT*RUN_V*15)+me.knockback*.23;
                if(length(own-center)<3.8) total-=8;
            }
            if(total>best.score) best={total,skill,area?center:me.pos+dir*25};
        }
        return best;
    }
public:
    Action decide(const Obs& obs) {
        state=&obs; const auto& me=obs.self();
        if(!me.alive) return {};
        if(lastRing>=0) shrink=clamp(lastRing-obs.radius,0,.05);
        lastRing=obs.radius;
        home=findHome(); enemies.clear();focus=-1;
        double top=-1e20;
        for(const auto& p:obs.players) if(p.alive&&p.team!=me.team) {
            enemies.push_back(p.seat); forecast(p);
            double threat=-length(expected(p.seat,0)-me.pos)-.015*p.hp;
            if(threat>top){top=threat;focus=p.seat;}
        }
        if(focus<0) return {};
        for(int e:enemies) anticipate(e);
        myPos[obs.tick%64]=me.pos; myVel[obs.tick%64]=me.velocity;
        for(int e:enemies) {
            for(int j=0;j<PATH;++j) foePath[e][j]=expected(e,j);
            rangePref[e]=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH)?2.0:has(me.seat,ARCANE_LANCE)?6.3:12.2;
            if(enemies.size()>1) rangePref[e]=std::max(11.5,rangePref[e])+1.;
        }
        relativeSpace=clamp((obs.radius-2.)/13.,.10,1.);
        runeReward=1.;
        if(!obs.runes.empty()) {
            const Vec r=obs.runes.front().pos;
            double od=length(r-me.pos), rival=1e5;
            for(int e:enemies) rival=std::min(rival,length(expected(e,4)-r));
            runeReward=clamp(1.15+.085*(rival-od),.44,1.4);
        }
        allLava=obs.radius<=EPS;
        if(!allLava&&!info.map.islands.empty()&&!obs.bridge_active) {
            allLava=true;
            for(const auto& c:info.map.islands) if(length(c.pos)<=c.radius+obs.radius)allLava=false;
        }
        healthLead=true;for(int e:enemies)if(obs.players[e].hp+4.>=me.hp)healthLead=false;
        recovery=clamp((1.70-depth(me.pos,obs.radius,obs.tick+10))*1.2,0.,3.8);
        if(recovery>.001&&!allLava)updateEscape();
        makeHazards(); Route path; chosenMove=movement(path);
        Action act{chosenMove,-1,{},0};
        previous=chosenMove;
        if(ready(SHIELD)&&path.danger>7) {act.skill=SHIELD;act.target=me.pos;return act;}
        if(me.cast==DRAIN){act.move={};return act;}
        if(me.cast>=0||me.rush_end>obs.tick||me.gcd_end>obs.tick) return act;
        Cast best;
        for(int s:loadout) {
            if(!ready(s)) continue;
            if(s==TELEPORT||s==WIND_STEP) {
                Vec castPos=origin(s);double range=SKILLS[s].range;
                for(int i=0;i<ANGLES+int(obs.runes.size());++i) {
                    Vec target=i<ANGLES?me.pos+dirs[i]*range:obs.runes[0].pos;
                    target=me.pos+limit(target-me.pos,range);
                    Vec land=physics::blink_landing(info.map,castPos,target,range);
                    if(length(land-me.pos)<.85) continue;
                    Vec kb=me.knockback*.36,slide=land;
                    double postDanger=0, minDepth=100;
                    for(int j=1;j<13;++j) {
                        Vec old=slide;
                        double drag=friction(slide);
                        slide=travel(slide,(kb+normalized(home-slide)*(norm2(kb)>25?1.5:3.))*DT,kb);
                        kb=kb*drag;
                        postDanger=std::max(postDanger,hazardCost(old,slide,j,me.armor_end>obs.tick+j));
                        minDepth=std::min(minDepth,depth(slide,obs.radius,obs.tick+j));
                        for(auto& w:obs.warnings) if(w.skill==METEOR&&w.fire_tick==obs.tick+j&&length(slide-w.pos)<2.9)
                            postDanger=std::max(postDanger,w.owner==me.seat?14.:50.);
                    }
                    double gain=positional(slide,12)-positional(path.end,18);
                    double badLanding=std::max(0.,-.2-minDepth);
                    double rescue=std::max(0.,-depth(path.end,obs.radius,obs.tick+20))-
                                  std::max(0.,-depth(slide,obs.radius,obs.tick+13));
                    double value=gain*2.+(path.danger-postDanger)*.92+rescue*3.8-15.-badLanding*2.;
                    if(!obs.runes.empty()&&length(land-obs.runes[0].pos)<1.31&&length(me.pos-obs.runes[0].pos)>1.65)
                        value+=15.+std::min(25.,MAX_HP-me.hp);
                    if(value>std::max(7.,best.score)) best={value,s,target};
                }
                continue;
            }
            if(s==DRAIN) {
                if(norm2(me.knockback)<.002&&depth(me.pos,obs.radius,obs.tick+4)>0&&path.danger<12) {
                    double value=std::min(20.,MAX_HP-me.hp)+7;
                    if(value>best.score) best={value,s,me.pos};
                }
                continue;
            }
            if(s==RUSH && (depth(me.pos,obs.radius,obs.tick+3)<0||depth(path.end,obs.radius,obs.tick+18)<-1.2)) {
                for(int i=0;i<ANGLES;i+=2) {
                    Vec from=origin(s),delta=dirs[i]*4.8,kb=me.knockback*.76,p=from;
                    for(int j=0;j<6;++j) {Vec next=travel(p,delta/6+kb*DT,kb);kb=kb*friction(p);p=next;}
                    double gain=depth(p,obs.radius,obs.tick+8)-depth(path.end,obs.radius,obs.tick+18);
                    double score=8.*gain-5.;
                    if(score>std::max(9.,best.score)) best={score,s,me.pos+dirs[i]*10};
                }
            }
            if(s==SHIELD) continue;
            if(s==ARCANE_LANCE) {auto c=lance();if(c.score>best.score) best=c;continue;}
            for(int e:enemies) {
                if(s==SHOCKWAVE||s==RUSH) {
                    Vec p=expected(e,s==RUSH?6:2), dir=normalized(p-me.pos);
                    double d=length(p-me.pos);
                    if(d>(s==RUSH?5.6:3.48)) continue;
                    double v=SKILLS[s].damage+pushValue(p,dir,SKILLS[s].knockback)+7;
                    if(v>best.score) best={v,s,me.pos+dir*5};
                    continue;
                }
                auto c=attack(s,e);
                if(s!=METEOR && SKILLS[s].knockback>0) {
                    for(auto& w:obs.warnings) if(w.owner==me.seat && w.skill==METEOR) {
                        int until=w.fire_tick-obs.tick;
                        double hitTime=SKILLS[s].windup+length(expected(e,6)-me.pos)/(std::max(1.,SKILLS[s].speed)*DT);
                        if(hitTime+1<until&&length(expected(e,until)-w.pos)<2.5) c.score*=.43;
                    }
                }
                if(c.score>best.score) best=c;
            }
        }
        if(best.score>5) {act.skill=best.skill;act.target=best.at;if(best.skill==DRAIN) act.move={};}
        return act;
    }
};
} // namespace tactics
