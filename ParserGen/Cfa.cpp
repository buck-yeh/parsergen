/*
 *      CFA stands for Context-Free Automata, I think ...
 */
#include "Cfa.h"
//-------------------------------------------------------
#include "bux/StrUtil.h"    // HRTN()
#include "bux/XException.h" // RUNTIME_ERROR()
#include <algorithm>        // std::ranges::all_of()
#include <cstdio>           // std::fflush()
#include <print>            // std::print()
#include <span>             // std::span<>

namespace {

//
//      In-Module Types
//
typedef C_LexSetT<I_ProductionTerm> C_Alphabet;

class FC_CreateClosure
{
public:

    // Nonvirtuals
    FC_CreateClosure(const C_ParserInfo &parsed);
    void operator()(C_StateItems &dst) const;
    operator bool() const { return m_Ready; }

private:

    // Types
    typedef std::vector<const C_IndexedProd*> C_ProdPtrs;

    struct C_FunctionalAttrs
    {
        // Data
        C_Lookahead         m_Firsts;
        C_ProdPtrs          m_prods;      // productions of the nonterminal, in grammar order
        bool                m_Nullable;   // nullable <=> e-productive

        // Nonvirtuals
        C_FunctionalAttrs(const C_ParserInfo &parsed): m_Firsts(parsed), m_Nullable(false)
            {}
    };
    typedef std::map<std::string,C_FunctionalAttrs> C_NtAttrs;

    struct C_DotInfo
    /*  Closure work for one (production, dot) whose symbol at the dot is a nonterminal.
        All of it is grammar-fixed, so the constructor computes it once for every closure.
    */
    {
        // Data
        const C_ProdPtrs    *m_prods{};         // productions of the nonterminal at the dot; null if none
        C_Lookahead         m_trailFirsts;      // FIRST() of the symbols past the dot
        bool                m_trailNullable{};  // tail is e-productive => inherit item lookahead

        // Nonvirtuals
        C_DotInfo(const C_ParserInfo &parsed): m_trailFirsts(parsed)
            {}
    };
    typedef std::vector<C_DotInfo> C_DotInfos;  // indexed by dot position, size = |m_Rval|+1

    // Data
    const C_ParserInfo      &m_Parsed;
    C_NtAttrs               m_AttrMap;
    std::vector<C_DotInfos> m_dotInfos;     // indexed by C_IndexedProd::m_serial
    bool                    m_Ready;

    // Nonvirtuals
    const C_FunctionalAttrs &getAttr(const std::string &) const;
};

typedef std::vector<std::pair<C_ReductionStep,const C_Lookahead*>> C_Kernel;
/*  Items of a goto kernel, in the order of C_StateItems. Each borrows the lookahead of the state
    item it advances; the lookahead is copied only when the kernel proves to be a new state.
*/

//
//      In-Module Functions
//
bool merge_into(C_Lookahead &dst, const C_Lookahead &src)
/*  Union src into dst and tell whether dst grew. Each insert is hinted with the position after
    the previous one, which spares most of the tree search that range insert pays per element,
    and unlike range insert it stays well-defined when src is dst.
*/
{
    const auto n = dst.size();
    for (auto pos = dst.begin(); auto const t: src)
        pos = std::next(dst.insert(pos, t));

    return dst.size() > n;
}

//
//      Implement In-Module Classes
//
FC_CreateClosure::FC_CreateClosure(const C_ParserInfo &parsed):
    m_Parsed(parsed),
    m_Ready(true)
{
    // Group the productions by nonterminal
    for (auto &i: parsed.productions())
        m_AttrMap.try_emplace(i.m_Lval, parsed).first->second.m_prods.emplace_back(&i);

    // Deduce nullabilities ( aka eps(), e-productivity ) as the least fixpoint
    bool changed;
    do
    {
        changed = false;
        for (auto &i: parsed.productions())
        {
            auto &nullable = m_AttrMap.at(i.m_Lval).m_Nullable;
            if (!nullable && std::ranges::all_of(i.m_Rval, [this](auto lex) {
                    const auto nt = dynamic_cast<const C_Nonterminal*>(lex);
                    return nt && getAttr(nt->m_id).m_Nullable;
                }))
                changed = nullable = true;
        }
    } while (changed);

    // Deduce null-free first terminals ( aka e-ffi(), e-free first function ) as the least fixpoint
    const auto add_firsts = [this](C_Lookahead &dst, std::span<I_ProductionTerm *const> seq) {
            // Union FIRST(seq) into dst and tell whether seq is e-productive
            for (const auto lex: seq)
                if (const auto nt = dynamic_cast<const C_Nonterminal*>(lex))
                {
                    const auto &attrs = getAttr(nt->m_id);
                    merge_into(dst, attrs.m_Firsts);
                    if (!attrs.m_Nullable)
                        return false;
                }
                else if (const auto t = dynamic_cast<const I_Terminal*>(lex))
                {
                    dst.insert(t);
                    return false;
                }
                else
                    RUNTIME_ERROR("Unknown type {}", HRTN(lex));

            return true;
        };
    do
    {
        changed = false;
        for (auto &i: parsed.productions())
        {
            auto &firsts = m_AttrMap.at(i.m_Lval).m_Firsts;
            const auto n = firsts.size();
            add_firsts(firsts, i.m_Rval);
            if (firsts.size() > n)
                changed = true;
        }
    } while (changed);

    // A reachable nonterminal neither nullable nor led by any terminal derives no terminal string
    std::set<std::string> reachable{"@"};
    for (std::vector<std::string> pending{"@"}; !pending.empty();)
    {
        const auto name = pending.back();
        pending.pop_back();
        for (auto const p: getAttr(name).m_prods)
            for (auto const lex: p->m_Rval)
                if (auto const nt = dynamic_cast<const C_Nonterminal*>(lex); nt && reachable.insert(nt->m_id).second)
                    pending.emplace_back(nt->m_id);
    }
    for (auto &i: reachable)
        if (const auto &attrs = getAttr(i); !attrs.m_Nullable && attrs.m_Firsts.empty())
        {
            std::print("Can't derive any terminal string from <{}>\n", i);
            m_Ready = false;
        }
    if (!m_Ready)
        return;

    // Precompute the closure work of every (production, dot)
    for (auto &p: parsed.productions())
    {
        const auto n = p.m_Rval.size();
        auto &infos = m_dotInfos.emplace_back(n+1, C_DotInfo(parsed));  // lands at [p.m_serial]
        for (auto dot = 0uz; dot < n; ++dot)
        {
            const auto nt = dynamic_cast<const C_Nonterminal*>(p.m_Rval[dot]);
            if (!nt)
                // Terminal at the dot -- nothing to expand
                continue;

            auto &di = infos[dot];
            di.m_prods = &getAttr(nt->m_id).m_prods;
            di.m_trailNullable = add_firsts(di.m_trailFirsts, std::span(p.m_Rval).subspan(dot+1));
        }
    }
}

void FC_CreateClosure::operator()(C_StateItems &dst) const
/*  What flows into the lookahead of an item (j,0) depends only on the items whose dot stands
    before the nonterminal of production j, never on j itself. So the lookahead is solved once
    per nonterminal, with a worklist instead of rescanning every item until nothing changes,
    and only then copied into each (j,0).
*/
{
    std::map<const C_ProdPtrs*,C_Lookahead> nt_la;      // per nonterminal, keyed by C_DotInfo::m_prods
    std::vector<const C_ProdPtrs*>          pending;    // nonterminals whose lookahead has grown
    const auto feed = [&](const C_DotInfo &di, const C_Lookahead &item_la) {
            if (!di.m_prods)
                // No nonterminal at the dot -- nothing to expand
                return;

            const auto [it, is_new] = nt_la.try_emplace(di.m_prods, m_Parsed);
            auto grown = merge_into(it->second, di.m_trailFirsts);
            if (di.m_trailNullable && merge_into(it->second, item_la))
                // Thru nullable prefix
                grown = true;

            if (is_new || grown)
                pending.emplace_back(di.m_prods);
        };
    for (auto &[item, la]: dst)
        feed(m_dotInfos[item.first->m_serial][item.second], la);

    while (!pending.empty())
    {
        const auto prods = pending.back();
        pending.pop_back();
        const auto &la = nt_la.at(prods);
        for (auto const j: *prods)
            feed(m_dotInfos[j->m_serial][0], la);
    }

    for (auto &[prods, la]: nt_la)
        for (auto const j: *prods)
            if (const auto [it, is_new] = dst.try_emplace(C_ReductionStep(j,0), la); !is_new)
                // Only the root item of state 0 can be there already
                merge_into(it->second, la);
}

const FC_CreateClosure::C_FunctionalAttrs &
    FC_CreateClosure::getAttr(const std::string &key) const
{
    const auto pa = m_AttrMap.find(key);
    if (pa == m_AttrMap.end())
        // Not found
        RUNTIME_ERROR("Key '{}' not found", key);

    return pa->second;
}

} // namespace

//
//      External Functions
//
size_t makeCfa              (
    const C_ParserInfo      &parsed,
    C_States                &states,
    C_GotoMap               &stateMap )
{
    // Categorize tokens within production rules
    size_t                  ret =0;
    const C_IndexedProd     *initProd =0;
    C_Alphabet              variables(parsed);
    C_Alphabet              nonterminals(parsed);
    C_Alphabet              alphabet(parsed);
    for (auto &i: parsed.productions())
    {
        for (auto &j: i.m_Rval)
        {
            if (dynamic_cast<C_Nonterminal*>(j))
                nonterminals.insert(j);
            else if (dynamic_cast<C_LexSymbol*>(j))
                variables.insert(j);
            else
                alphabet.insert(j);
        }
        if (i.m_Lval == "@")
        {
            if (initProd)
            {
                std::print("Root production rule expression <@> ::= ... can only be defined once\n");
                ++ret;
            }
            initProd = &i;
        }
    }
    if (!initProd)
    {
        std::print("Can't find start production\n");
        return ++ret;
    }

    // Ensure existency of production rules for each nonterminal
    for (auto &i: nonterminals)
    {
        const auto &name = dynamic_cast<const C_Nonterminal&>(*i).m_id;
        bool ok = false;
        for (auto &j: parsed.productions())
            if (j.m_Lval == name)
            {
                ok = true;
                break;
            }
        if (!ok)
        {
            std::print("Can't find any production for <{}>\n", name);
            return ++ret;
        }
    }
    for (auto &i: variables)
    {
        const auto &name = dynamic_cast<const C_LexSymbol&>(*i).m_Var;
        if (!parsed.hasLexSymbol(name))
        {
            std::print("Can't find macro resolution for ${}\n", name);
            return ++ret;
        }
    }
    alphabet.insert(nonterminals.begin(), nonterminals.end());
    alphabet.insert(variables.begin(), variables.end());

    FC_CreateClosure createClosure(parsed);
    if (!createClosure)
        return ++ret;

    std::print("Total {} lex-symbols {} nonterms {} literals\n", variables.size(), nonterminals.size(), alphabet.size());
    size_t stateId{};
    states.clear();
    stateMap.clear();
    C_State &state0 = states.emplace_back();
    state0.m_id = stateId++;
    const C_ReductionStep key0(initProd, 0);
    state0.m_rstep2la.try_emplace(key0, parsed).first->second.insert(0);
    createClosure(state0.m_rstep2la);

    /*  A goto kernel holds only items whose dot has passed a symbol, and closure adds or alters
        only items whose dot is at 0. So a kernel identifies its state as well as the whole
        closure does, compares at a fraction of the cost, and lets the closure be built only for
        a state not seen before. (State 0 has no such items, so no goto kernel can match it.)

        The key spells a kernel out by value: production, dot, lookahead count and lookahead ids
        of every item. C_Lookahead holds one term per lex id, but the grammar allocates a fresh
        term for every textual occurrence of a literal, so equal lookahead sets may hold different
        objects and must not be told apart by address.
    */
    std::map<std::vector<size_t>,const C_State*> kernel_to_state;
    const auto print_progress = [&]{
            std::print("\rstates = {}\tshifts = {}\x1b[K", states.size(), stateMap.size());
            std::fflush(stdout);    // the line holds no '\n', so a terminal would not show it yet
        };
    for (const auto &i: states)
    {
        // Goto kernels of state i, one per lex id after the dot, in ascending order of id
        auto by_next = std::map<const I_ProductionTerm*,C_Kernel,FC_LessLex>(parsed);
        for (auto &[item, la]: i.m_rstep2la)
            if (const auto &rval = item.first->m_Rval; item.second < rval.size())
                by_next[rval[item.second]].emplace_back(C_ReductionStep(item.first,item.second+1), &la);

        for (auto &[symbol, kernel]: by_next)
        {
            std::vector<size_t> key; // kernel signature
            for (auto &[item, la]: kernel)
            {
                key.insert(key.end(), {item.first->m_serial, item.second, la->size()});
                for (const auto t: *la)
                    key.emplace_back(parsed.prodTerm2id(t));
            }
            const auto [k, is_new] = kernel_to_state.try_emplace(std::move(key));
            if (is_new)
            {
                auto &t = states.emplace_back();
                t.m_id = stateId++;
                for (auto &[item, la]: kernel)
                    t.m_rstep2la.emplace_hint(t.m_rstep2la.end(), item, *la);

                createClosure(t.m_rstep2la);
                k->second = &t;
            }
            // Keys come in ascending order of state, then of lex id: each one goes to the end
            stateMap.emplace_hint(stateMap.end(), C_GotoKey(&i, symbol), k->second);
            if (!(stateMap.size() & 0x3FF))
                // Progress on a tty costs real time when done ~10^6 times
                print_progress();
        } // for (auto &[symbol, kernel]: by_next)
    } // for (const auto &i: states)
    print_progress();
    return ret;
}

//
//      Class Implementations
//
FC_LessGotoKey::FC_LessGotoKey(const C_ParserInfo &parsed): m_LessTerm(parsed)
{
}

bool FC_LessGotoKey::operator()(const C_GotoKey &a, const C_GotoKey &b) const
{
    return  a.first->m_id < b.first->m_id || (
            a.first->m_id == b.first->m_id && m_LessTerm(a.second,b.second));
}

C_GotoMap::C_GotoMap(const C_ParserInfo &parsed):
    std::map<C_GotoKey,const C_State*,FC_LessGotoKey>(parsed)
{
}
