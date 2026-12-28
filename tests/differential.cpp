#include "left.hpp"
#include "wall.hpp"
#include <iostream>

using namespace recheck;
constexpr char e231[]="1RB1RA_0LC0RF_1LD1LC_1RE1LB_---0RA_1RF0RD";
constexpr char e254[]="1RB1RA_1LC1RE_---0LD_1LE1LD_0RA0LF_1LF0LB";
constexpr char e403[]="1RB1RE_1RC0LD_1LB---_1RA1LD_1RA0RF_1RE0LC";

template<int W>
void compare(std::string_view text, bool mirror) {
    Machine m(text,mirror);
    TileTable<W> table(m);
    Left<W> left(table);
    left.push(0);
    constexpr int shift=65536;
    std::vector<unsigned char> tape(shift*2);
    int q=0,p=0,cut=1,n=0,services=0;
    auto read = [&](int pos) { return tape.at(shift+pos); };
    auto step = [&]() {
        auto rule=text.substr(q*7+read(p)*3,3);
        require(rule!="---", "unexpected reference halt");
        tape[shift+p]=static_cast<unsigned char>(rule[0]-'0');
        q=rule[2]-'A';
        p+=((rule[1]=='R')!=mirror?1:-1);
        ++n;
    };
    while(n<4000000){
        require(p==cut-1,"wrong raw head at service start");
        auto r=left.serve(q);
        int start=n,low=p;
        while(p<cut){
            low=std::min(low,p);
            step();
        }
        require(p==cut && q==r.state && r.cost==u64(n-start) && r.lowest==low,
                "disagreement on state, duration or minimum");
        for(int i=low-1;i<cut;++i)
            require(left.peek(cut-1-i)==read(i),"written bits disagree");
        ++services;
        if(services%7==2){
            left.push(read(cut++));
        }else{
            while(p>=cut && n<4000000) step();
        }
    }
    std::cout << W << "-bit tiles " << text << " checked " << services << " services\n";
}
void test_rules(){
    Machine m(e231);
    Wall wall{"1",""};
    Dispatcher d(m.size);
    u64 budget=10000;
    auto a=verify_right(m,d,wall,0,"",2,false,1,2,"",3,budget);
    require(a.base==7 && a.slope==2 && !a.exact,"wrong repeated cost");
    require(a.base+500*a.slope==1007,"wrong large cost");
    auto b=verify_right(m,d,wall,1,"",0,true,0,2,"",0,budget);
    require(b.base==1 && b.exact,"wrong exact rule");
    auto z=peel_rule(d,wall,4,"",0,true);
    require(z.exact && z.peel==0 && z.out==0,"wrong zero peel");
    auto w=peel_rule(d,wall,4,"0",0,false);
    require(!w.exact && w.peel==0 && w.out==0,"wrong cap peel");
    auto u=peel_rule(d,wall,4,"",5,false);
    require(!u.exact && u.peel==1 && u.out==4,"wrong unit peel");
}
int main(){
    test_rules();
    compare<5>(e231,false);compare<5>(e254,true);compare<5>(e403,false);
    compare<13>(e231,false);compare<13>(e254,true);compare<13>(e403,false);
    std::cout << "differential PASS\n";
}
