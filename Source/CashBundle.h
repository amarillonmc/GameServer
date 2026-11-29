#pragma once
#include <cerrno>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace CashBundle
{
    enum { MaxMembers = 45, MaxPackages = 512 };
    struct Product { int group, variant, item; };
    struct Recipe { int wallet; std::vector<Product> products; };
    typedef std::map<int,Recipe> Table;
    struct Rules
    {
        bool valid;
        Table packages;
        Rules() : valid(true) {}
    };
    inline bool Number(std::istringstream& stream, int limit, int& result)
    {
        std::string token;
        if (!(stream >> token)) return false;
        int value = 0;
        for (size_t i=0;i<token.size();++i)
        {
            if (token[i]<'0' || token[i]>'9') return false;
            value=value*10+(token[i]-'0');
            if (value>limit) return false;
        }
        result=value;
        return true;
    }
    inline bool Parse(std::istream& input, Table& table, int& lineNumber)
    {
        std::string line; lineNumber=0;
        while (std::getline(input,line))
        {
            ++lineNumber;
            if (lineNumber==1 && line.compare(0,3,"\xEF\xBB\xBF")==0) line.erase(0,3);
            size_t comment=line.find("//"); if (comment!=std::string::npos) line.erase(comment);
            std::istringstream fields(line); fields>>std::ws;
            if (fields.eof()) continue;
            int id,count; Recipe recipe;
            if (!Number(fields,65535,id) || !Number(fields,255,recipe.wallet) ||
                (recipe.wallet!=252 && recipe.wallet!=253 && recipe.wallet!=0) || !Number(fields,MaxMembers,count)) return false;
            for (int i=0;i<count;++i)
            {
                Product product;
                if (!Number(fields,65535,product.group) || !Number(fields,65535,product.variant) || !Number(fields,8191,product.item)) return false;
                recipe.products.push_back(product);
            }
            std::string extra;
            if (fields>>extra || table.size()>=MaxPackages || !table.insert(std::make_pair(id,recipe)).second) return false;
        }
        return input.eof() && !input.bad();
    }
    inline bool Load(Rules& rules,const char* file,int& line)
    {
        errno=0; std::ifstream input(file);
        Table next; line=0;
        rules.valid=input.is_open() ? Parse(input,next,line) : errno==ENOENT;
        if (rules.valid) rules.packages.swap(next);
        return rules.valid;
    }
    enum Result { Original, Rejected, Granted };
    template<class Purchase>
    Result Fulfill(const Rules& rules, int packageID, int wallet, Purchase& buy)
    {
        if (!rules.valid) return Rejected;
        Table::const_iterator found=rules.packages.find(packageID);
        if (found==rules.packages.end()) return Original;
        const Recipe& recipe=found->second;
        size_t count=recipe.products.size();
        if (count==0 || count>MaxMembers || wallet!=recipe.wallet || !buy.Space((int)count)) return Rejected;
        int indices[MaxMembers];
        for (size_t i=0;i<count;++i)
        {
            indices[i]=buy.Resolve(recipe.products[i]);
            if (indices[i]<0) return Rejected;
        }
        if (!buy.Pay()) return Rejected;
        buy.Accept();
        for (size_t i=0;i<count;++i) buy.Deliver(indices[i]);
        buy.Finish();
        return Granted;
    }
}
