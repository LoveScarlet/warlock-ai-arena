from pathlib import Path
p=Path('work')
d=(p/'v12.inc').read_text()
d=d.replace('    double mineCover=0;', '''    double mineCover=0;
    bool contested=false;''')
d=d.replace('        style=enemies.size()>1 ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};', '''        int closeEnemies=0;
        for(int e:enemies) if(length(expected(e,8)-me.pos)<11.5)++closeEnemies;
        contested=enemies.size()>1 && (closeEnemies>=2 || info.map.bridge_until>0);
        style=contested ? Style{.78,1.23,.77,.72,1.5,1.8,1.55} : Style{};''')
d=d.replace('if(s==FIRE_MINE&&enemies.size()>1)', 'if(s==FIRE_MINE&&contested)')
(p/'v15.inc').write_text(d)
