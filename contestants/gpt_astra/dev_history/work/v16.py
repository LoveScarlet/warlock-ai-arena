from pathlib import Path
p=Path('work')
d=(p/'v12.inc').read_text()
d=d.replace('    double mineCover=0;', '''    double mineCover=0;
    bool precise=false;
    bool dividedFight() const {
        if(info.map.islands.size()<2)return false;
        // Across an island gap the enemy's return route is a predictable place to arm a mine.
        for(int e:enemies) {
            Vec a=state->self().pos, b=expected(e,4);
            bool meOnIsland=false, rivalOnIsland=false, shared=false;
            for(const auto& c:info.map.islands) {
                bool own=norm2(a-c.pos)<=sq(c.radius);
                bool rival=norm2(b-c.pos)<=sq(c.radius);
                meOnIsland|=own;rivalOnIsland|=rival;shared|=own&&rival;
            }
            if(shared || (!meOnIsland&&!rivalOnIsland))continue;
            int gap=0;
            for(int k=1;k<8;++k) {
                Vec q=a+(b-a)*(k/8.);
                if(!info.map.safe(q,state->radius,std::max(state->tick,info.map.bridge_until)))++gap;
            }
            if(gap>=2)return true;
        }
        return false;
    }''')
d=d.replace('style=enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};', '''precise=enemies.size()==1 || dividedFight();
        style=precise && enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};''')
d=d.replace('if(mineCover>0)', 'if(precise && mineCover>0)')
d=d.replace('int count=state->radius<6.0?', 'int count=precise && state->radius<6.0?')
d=d.replace('Cast best=intercept(path.danger);','Cast best=precise ? intercept(path.danger) : Cast{};')
d=d.replace('if(s==FIRE_MINE&&enemies.size()>1)', 'if(s==FIRE_MINE&&precise&&enemies.size()>1)')
d=d.replace('        if(best.score>5) {\n            int windup=', '''        if(best.score>5 && !precise){act.skill=best.skill;act.target=best.at;return act;}
        if(best.score>5) {
            int windup=''')
(p/'v16.inc').write_text(d)
