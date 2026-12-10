from pathlib import Path
p=Path('work')
d=(p/'v12.inc').read_text()
d=d.replace('    bool allLava=false, ahead=false;', '''    bool allLava=false, ahead=false;
    double islandRisk=0;''')
d=d.replace('        if(mineCover>0) {','''        if(enemies.size()>1) {
            double radius=state->radius;
            v-=1.50*std::max(0.,length(p)-std::max(2.,radius*.23));
            if(islandRisk>0) {
                double exposure=0.;
                for(int a=0;a<ANGLES;a+=ANGLES/4) {
                    Vec site=p+dirs[a]*3.8;
                    exposure+=clamp(1.-depth(site,radius,state->tick+18),0.,4.);
                }
                v-=islandRisk*exposure*.28;
            }
        }
        if(mineCover>0) {''')
d=d.replace('if(enemies.size()>1) rangePref[e]=std::max(11.5,rangePref[e])+1.;','''if(enemies.size()>1) rangePref[e]=9.0;''')
d=d.replace('style=enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};', '''style=enemies.size()>1 ? Style{1.25,1.0,1.15,.95,1.35,1.55,1.10} : Style{};
        islandRisk=info.map.islands.empty()?0.:1.;''')
d=d.replace('place(me.pos);place(home);place(me.pos+chosenMove*3.1);','''place(me.pos);place(home);place(me.pos+chosenMove*3.1);
        for(int e:enemies) place(me.pos+normalized(expected(e,8)-me.pos)*3.0);''')
d=d.replace('reserve+=2.*clamp(1.-length(p-home)/9.,0.,1.);','''reserve+=3.4*clamp(1.-length(p-home)/9.,0.,1.);''')
(p/'v13.inc').write_text(d)
