from pathlib import Path
b=Path('work')
d=(b/'v8.inc').read_text().replace('using namespace warlock;','#include <queue>\nusing namespace warlock;',1)
a=d.index('    Vec refuge{};');z=d.index('    int focus=',a)
d=d[:a]+'''    struct EscapeMap {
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
'''+d[z:]
d=d.replace('                double dist=length(src-p);','''                double dist=length(src-p);
                for(int s:{METEOR,GRAVITY}) if(has(id,s)&&mem[id].next[s]<=start && dist<19) {
                    Vec lead=p+limit(v*(s==METEOR?.95:.57),s==METEOR?4.6:2.7);
                    areas.push_back({id,start,s,p,lead});
                }''')
d=d.replace('        incoming.erase(','''        for(const auto& w:state->warnings) if(w.owner!=me.seat&&w.skill==METEOR)
            mem[w.owner].next[METEOR]=w.fire_tick-23+SKILLS[METEOR].cooldown;
        for(const auto& f:state->fields) if(f.owner!=me.seat)
            mem[f.owner].next[GRAVITY]=f.end_tick-49+SKILLS[GRAVITY].cooldown;
        areas.erase(std::remove_if(areas.begin(),areas.end(),[&](const AreaCast& c) {
            return tick-c.tick>(c.skill==METEOR?18:11) || mem[c.seat].next[c.skill]>c.tick+10;
        }),areas.end());
        incoming.erase(''')
d=d.replace('        double v=terrainScore(p,j);','''        if(allLava) {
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
        }''')
d=d.replace('        makeHazards(); Route path;', '''        allLava=obs.radius<=EPS;
        if(!allLava&&!info.map.islands.empty()&&!obs.bridge_active) {
            allLava=true;
            for(const auto& c:info.map.islands) if(length(c.pos)<=c.radius+obs.radius)allLava=false;
        }
        healthLead=true;for(int e:enemies)if(obs.players[e].hp+4.>=me.hp)healthLead=false;
        recovery=clamp((1.70-depth(me.pos,obs.radius,obs.tick+10))*1.2,0.,3.8);
        if(recovery>.001&&!allLava)updateEscape();
        makeHazards(); Route path;''')
(b/'v11.inc').write_text(d)
