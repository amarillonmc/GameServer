#include "../Source/Plugins/StaticItemOptions/OptionRules.h"
#include <cassert>
#include <fstream>
#include <sstream>

namespace R = StaticItemOptions::Rules;
static int sample, draws;
static int Draw() { ++draws; return sample; }

int main(int argc, char** argv) {
    assert(argc == 2);
    R::Table shipped;
    std::string error;
    std::ifstream config(argv[1]);
    assert(R::Read(config,shipped,error));
    R::Item staff = {5*512+10,13,2,0,0,-1,0};
    R::Item bronze = {8*512,13,0,0,0,-1,3};
    auto active = R::Collect(shipped,{staff,bronze});
    assert(R::Evaluate(active,7,0,nullptr).value == 30);
    assert(R::Evaluate(active,53,0,nullptr).value == 15);
    sample = 99;
    assert(R::Evaluate(active,3,1,Draw).triggered);
    sample = 100;
    assert(!R::Evaluate(active,3,1,Draw).triggered);
    assert(!R::Evaluate(active,3,2,Draw).triggered);
    staff.excellent=1; bronze.level=9;
    active=R::Collect(shipped,{staff,bronze});
    assert(active.size()==1 && active.front().effect==7);
    assert(R::Collect(shipped,{}).empty());

    std::istringstream settings("0\n"
        "13 10 5 15 0 1 2 -1 -1 54 7 10000 0 1\n"  // two rings, +14
        "13 10 5 15 0 1 2 -1 -1 53 5 10000 0 0\n"  // two rings, +5
        "13 10 5 15 0 1 2 -1 -1 32 3 4000 2 1\n"   // one roll at 80%, 3 seconds
        "13 10 5 15 0 1 2 -1 10 32 2 10000 2 0\n"  // additional independent 2 seconds
        "13 37 0 15 0 -1 0 4 8 3 0 0 1 0\nend\n");
    R::Table rules;
    assert(R::Read(settings,rules,error));
    R::Item ring={13*512+10,5,0,1,2,-1,10};
    R::Item second=ring; second.slot=11;
    R::Item fenrir={13*512+37,0,0,0,0,4,8};
    active=R::Collect(rules,{ring,second,fenrir});
    assert(R::Evaluate(active,54,0,nullptr).value==14);
    assert(R::Evaluate(active,53,0,nullptr).value==5);
    draws=0; sample=7999;
    assert(R::Evaluate(active,32,2,Draw).value==5 && draws==1);
    sample=8000;
    assert(R::Evaluate(active,32,2,Draw).value==2);
    assert(!R::Evaluate(active,32,1,Draw).triggered);
    draws=0;
    assert(!R::Evaluate(active,3,1,Draw).triggered && draws==0);
    ring.ancient=0; second.sockets=1; fenrir.fenrir=2;
    assert(R::Collect(rules,{ring,second,fenrir}).empty());

    for (const char* bad : {
        "0\n8 0 16 15 0 -1 0 -1 -1 7 30 10000 0 0\nend",
        "0\n8 0 0 15 0 -1 0 -1 -1 52 5 10000 0 0\nend",
        "0\n8 0 0 15 0 -1 0 -1 -1 7 30 500 0 0\nend",
        "0\n8 0 0 15 0 -1 0 -1 -1 7 30 10000 1 0\nend",
        "0\n8 0 0 15 0 -1 0 -1 -1 7 30 10000 0 0\n1 2 3\nend",
        "0\nend\nextra", "0\n", "0\n8 511 0 15 0 -1 0 -1 -1 3 0 1 0 0\nend"}) {
        std::istringstream file(bad);
        assert(!R::Read(file,rules,error) && !error.empty() && rules.size()==2);
    }
    int total=0;
    for (int id=0; id<=56; ++id) if (R::Describe(id)) ++total;
    assert(total==48);
}
