from pathlib import Path
src=Path('work/v3.inc')
d=src.read_text()
def rep(a,b):
 global d
 if a not in d: raise ValueError(a[:50])
 d=d.replace(a,b)
rep('using namespace warlock;', '#include <queue>\nusing namespace warlock;')
rep('    double safestDepth=0;', '''    struct Navigation {
        int n=0,tick=-100,id=-1;
        double origin=0,step=.75;
        Vec target{};
        std::vector<float> cost;
        std::vector<unsigned char> open;
        Vec point(int index) const {return {origin+step*(index%n),origin+step*(index/n)};}
        int cell(Vec p) const {
            int x=std::clamp(int(std::lround((p.x-origin)/step)),0,n-1);
            int y=std::clamp(int(std::lround((p.y-origin)/step)),0,n-1);
            return y*n+x;
        }
        double distance(Vec p) const {
            if(cost.empty()) return length(p-target);
            int anchor=cell(p); double v=1e4;
            for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
                int i=anchor+y*n+x;
                if(i<0||i>=n*n||!open[i]) continue;
                v=std::min(v,cost[i]+length(p-point(i)));
            }
            return v>200?length(p-target)+2:std::max(length(p-target),v);
        }
    } runeNav, foeNav;
    double meleeConfidence=0, availableDepth=0;
    int huntTarget=-1;
    void nav(Navigation& g,Vec goal,int key,int interval) {
        if(g.tick+interval>state->tick&&g.id==key&&length(g.target-goal)<2.3) return;
        g.id=key;g.tick=state->tick;g.target=goal;
        if(!g.n) {
            int size=int(std::ceil((info.initial_ring+3)/g.step));
            g.n=2*size+1;g.origin=-size*g.step;g.open.resize(g.n*g.n);
            for(int i=0;i<g.n*g.n;++i) g.open[i]=info.map.open(g.point(i),BODY_R+.04);
        }
        g.cost.assign(g.n*g.n,1e4f);
        int at=g.cell(goal);
        if(!g.open[at]) {
            double best=1e6;
            for(int i=0;i<g.n*g.n;++i) if(g.open[i]&&norm2(g.point(i)-goal)<best){best=norm2(g.point(i)-goal);at=i;}
        }
        using Node=std::pair<float,int>;
        std::priority_queue<Node,std::vector<Node>,std::greater<Node>> q;
        g.cost[at]=float(length(g.point(at)-goal));q.emplace(g.cost[at],at);
        std::vector<float> penalty(g.n*g.n);
        for(int i=0;i<g.n*g.n;++i) if(g.open[i]) {
            double margin=depth(g.point(i),state->radius,state->tick+18);
            penalty[i]=float(1.0+clamp((.22-margin)*3.3,0.,7.5));
        }
        while(!q.empty()) {
            auto node=q.top();q.pop();int idx=node.second;
            if(node.first!=g.cost[idx]) continue;
            int x=idx%g.n,y=idx/g.n;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if(!dx&&!dy) continue;
                if(x+dx<0||x+dx>=g.n||y+dy<0||y+dy>=g.n) continue;
                int next=idx+dx+dy*g.n;
                if(!g.open[next]||(dx&&dy&&(!g.open[idx+dx]||!g.open[idx+dy*g.n]))) continue;
                float alt=float(node.first+(dx&&dy?1.4142:1.)*g.step*.5*(penalty[idx]+penalty[next]));
                if(alt<g.cost[next]){g.cost[next]=alt;q.emplace(alt,next);}
            }
        }
    }''')
rep('double dist=length(p-state->runes[0].pos);','double dist=runeNav.distance(p);')
rep('        return v;\n    }\n    struct Route', '''        if(huntTarget>=0 && meleeConfidence>0) {
            Vec enemy=foePath[huntTarget][std::min(PATH-1,j)];
            double dist=length(p-enemy);
            double navDist=foeNav.distance(p);
            v-=meleeConfidence*(1.40*std::max(0.,std::min(navDist,25.)-2.3)+.52*dist);
            Vec attackDir=normalized(enemy-p);
            v+=meleeConfidence*clamp(dot(attackDir,normalized(enemy-home))*2.0,-2.,2.);
        }
        return v;
    }
    struct Route''')
a=d.index('        Cast best;\n        for(int s:loadout)')
d=d[:a]+d[a:].replace('        Cast best;\n        for(int s:loadout)', '        Cast best;\n        if(ready(RUSH)) best=rushCast(path);\n        for(int s:loadout)',1)
rep('            if(!ready(s)) continue;\n            if(s==TELEPORT', '            if(!ready(s)||s==RUSH) continue;\n            if(s==TELEPORT')
rep('            if(s==SHIELD) continue;', '''            if(s==SHOCKWAVE) {
                double value=0; Vec from=origin(s);
                for(int e:enemies) {
                    Vec ep=expected(e,2);double chance=0;
                    auto& f=mem[e].future;
                    for(int k=0;k<MODELS;++k)
                        chance+=f.weight[0][k]*clamp((3.82-length(f.model[k][2]-from))/.54,0.,1.);
                    value+=chance*(12.+pushValue(ep,normalized(ep-from),40)+8.);
                }
                if(value>best.score) best={value,s,from};
                continue;
            }
            if(s==SHIELD) continue;''')
a=d.index('    double launchOriginTime')
d=d[:a]+'''    Cast rushCast(const Route& path) const {
        const auto& me=state->self();
        Vec from=origin(RUSH);
        double before=positional(path.end,PATH-1);
        Cast best;
        for(int i=0;i<ANGLES+int(enemies.size());++i) {
            Vec dir=i<ANGLES?dirs[i]:normalized(expected(enemies[i-ANGLES],6)-from);
            Vec pos=from,kb=me.knockback*.78;
            double hit=0, approach=0, crossed=0;
            for(int j=0;j<6;++j) {
                Vec want=(dir*16.+kb)*DT;
                Vec next=travel(pos,want,kb);
                for(int e:enemies) {
                    const auto& f=mem[e].future;
                    double prob=0;
                    for(int k=0;k<MODELS;++k) {
                        Vec a=f.model[k][j+2]-pos, b=f.model[k][j+3]-next;
                        double d=std::sqrt(nearSegment2({},a,b));
                        prob+=f.weight[0][k]*clamp((1.50-d)/.64,0.,1.);
                    }
                    if(prob>.10) {
                        Vec target=expected(e,j+3);
                        double power=state->players[e].shield_end>state->tick+j+2?16.:36.;
                        double value=prob*(16.+pushValue(target,dir,power));
                        hit=std::max(hit,value);
                    }
                }
                if(depth(next,state->radius,state->tick+j)<0) crossed+=.95;
                if(norm2(next-pos-want)>.015){pos=next;break;}
                pos=next;kb=kb*friction(pos);
                if(hit>19) break;
            }
            double safety=terrainScore(pos,10)-terrainScore(path.end,19);
            if(!state->runes.empty()) {
                double pickup=length(state->runes[0].pos-pos);
                if(pickup<1.32&&length(state->runes[0].pos-me.pos)>2.1) approach+=8+std::min(24.,MAX_HP-me.hp);
            }
            double progress=positional(pos,10)-before;
            double escape=std::max(0.,safety)*2.6+std::min(26.,path.danger*.65);
            double value=hit+escape+approach+clamp(progress*.95,-10.,16.)-6.-crossed
                         -2.5*std::max(0.,-depth(pos,state->radius,state->tick+8));
            if(hit<6 && safety<1 && approach<6 && path.danger<10) value-=13.;
            if(value>std::max(6.,best.score)) best={value,RUSH,me.pos+dir*10.};
        }
        return best;
    }
'''+d[a:]
rep('        makeHazards(); Route path;', '''        bool melee=has(me.seat,SHOCKWAVE)||has(me.seat,RUSH);
        huntTarget=-1;meleeConfidence=0;
        if(!obs.runes.empty()) nav(runeNav,obs.runes.front().pos,obs.runes.front().id,65);
        if(melee) {
            double best=-1e9;
            for(int e:enemies) {
                Vec ep=expected(e,4);
                double near=length(ep-me.pos);
                double merit=-near+.035*(MAX_HP-obs.players[e].hp)+.6*std::max(0.,5.-depth(ep,obs.radius,obs.tick));
                if(merit>best){best=merit;huntTarget=e;}
            }
            int next=std::min(has(me.seat,RUSH)?me.cd_end[RUSH]:99999,has(me.seat,SHOCKWAVE)?me.cd_end[SHOCKWAVE]:99999);
            double duel=clamp(1.0-(next-obs.tick-7)/44.,0.,1.);
            if(enemies.size()==1) {
                meleeConfidence=duel;
                rangePref[huntTarget]=10.8-9.3*duel;
            } else {
                double near=length(expected(huntTarget,0)-me.pos);
                double risk=0;for(int e:enemies) if(e!=huntTarget) risk+=clamp((13.-length(expected(e,0)-me.pos))/8.,0.,1.);
                double finish=clamp((82.-obs.players[huntTarget].hp)/55.,0.,1.);
                meleeConfidence=duel*clamp(.48+finish*.63-risk*.55-(near-8.)*.045,0.,1.);
                for(int e:enemies) rangePref[e]=(e==huntTarget?13.-11.*meleeConfidence:14.);
            }
            if(meleeConfidence>.02) nav(foeNav,expected(huntTarget,7),huntTarget,21);
            else meleeConfidence=0;
        }
        makeHazards(); Route path;''')
rep('int tick=state->tick;\n        Vec launch=origin', 'int tick=state->tick;\n        Vec launch=origin')
src.write_text(d)
