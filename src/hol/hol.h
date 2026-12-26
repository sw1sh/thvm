// The state of the higher-order search (src/hol/_.c).

typedef u32 HolTy;
typedef u32 HolTm;

enum { HOL_VAR, HOL_BV, HOL_SYM, HOL_APP, HOL_LAM };

enum { HOLS_USER, HOLS_TRUE, HOLS_FALSE, HOLS_NOT, HOLS_AND, HOLS_OR, HOLS_IMP, HOLS_IFF,
       HOLS_EQ, HOLS_PI, HOLS_SIGMA, HOLS_CHOICE };

enum { HOL_CACHE = 1 << 14, HOL_MAX_VAR = 4096, HOL_MAX_ARGS = 64, HOL_MAX_WEIGHT = 200000,
       HOL_MAX_DEPTH = 4000, HOL_CHAIN = 64 };

typedef struct {
  HolTy       dom;   // 0 for a base type
  HolTy       cod;
  const char *name;
} HolType;

typedef struct {
  const char *name;
  HolTy       ty;
  HolTm       tm;
  u32         occ;
  u32         prec;
  u32         rules;     // first rewrite rule of this head symbol, plus one
  HolTm       def;       // its unfolded definition, or 0
  u32         def_input; // the input that defines it
  u8          kind;
  u8          skolem;
} HolSym;

typedef struct {
  u32   a;       // variable number, bound index, symbol, function or body
  u32   b;       // argument
  HolTy ty;
  HolTm head;    // head of the application spine
  u32   weight;
  u16   nv;      // one more than the largest free variable, 0 when ground
  u16   nargs;
  u16   depth;
  u8    kind;
  u8    loose;   // one more than the largest loose bound index
} HolNode;

typedef struct {
  u64   key;
  HolTm t, x, r;
} HolMemo;

typedef struct Hol Hol;

#define HN(t)     (h->node[t])
#define HK(t)     (h->node[t].kind)
#define HSYM(t)   (h->sym[h->node[t].a])
#define HARROW(y) (h->type[y].dom != 0)


enum { HOL_CHUNK = 1 << 20, HOL_PATTERNS = 96 };

typedef struct {
  u32 cl;
  u8  lit;
  u8  side;
  u32 t;
} HolEntry;

typedef struct {
  HolEntry *v;
  u32       n;
  u32       cap;
} HolIndex;

typedef struct {
  u64 key;
  u32 id;
} HolHeapItem;

typedef struct {
  HolHeapItem *v;
  u32          n;
  u32          cap;
} HolHeap;

// One search configuration.
typedef struct {
  const char *name;
  u8    select;    // 0 maximal literals, 1 the heaviest negative literal, 2 the
                   // lightest, 3 one literal of any sign
  u8    depth;     // branching steps of a unifier
  u8    unifiers;  // unifiers per pair
  u8    open;      // unfinished unification constraints stay in the conclusion
  u8    ext;       // extensionality: clashes of Boolean or function type stay
  u8    prim;      // primitive instantiation: 0 none, 1 projections, equations
                   // of arguments and negation, 2 the connectives, 3 the quantifiers
  u8    prim_max;  // instantiations in one clause's history
  u8    flex;      // resolve on atoms with a variable head
  u8    grow;      // such atoms are eligible beside larger ones
  u8    cases;     // split on Boolean subterms of clauses below 8 * cases literals
  u8    unfold;    // 1 definitions, 2 every equation that can define a constant
  u8    abstract;  // instantiate predicate variables with abstracted goal literals
  u8    sine;      // premise selection depth, 0 all
  u8    support;   // only the goal's clauses start passive
  u8    ground;    // ground instances alone (Hol.instances)
  u8    split;     // split clauses into components under a SAT solver
  u8    fluid;     // rewrite subterms with a variable at the head; 2 orders
                   // nothing above an applied variable that it lacks and
                   // keeps equations of functions applied, d (e G) X = G X
  u8    test;      // if-then-else at the types that function variables yield
  u8    apply;     // try X a = f b with X the function part of the other side
  u8    inverse;   // an inverse for each function shown injective
  u8    naming;    // name a literal when its clause would give more clauses
  u8    age;       // clauses by age for every weight clauses by weight
  u8    weight;
  float nongoal;   // weight factor of clauses not derived from the goal
} HolCfg;

typedef struct {
  HolTm       f;
  HolTm       g;           // f with the definitions unfolded
  const char *name;
  const char *role;        // in the problem
  u8          goal;        // the negated conjecture (f holds its negation) or a hypothesis
  u8          conjecture;  // f is its negation
  u8          instance;    // name is the polymorphic formula f is a type instance of
  u8          definition;
  u8          used;        // selected
  u8          put;         // in the search
  u8          is_def;      // unfolded everywhere
  u32         ndef;        // definitions unfolded into it
  u32        *def;
} HolInput;

typedef struct HolSkolem HolSkolem;
typedef struct HolRule   HolRule;
typedef struct HolClause HolClause;
typedef struct HolBuild  HolBuild;

struct Hol {
  HolNode *node;
  u32      nnode;
  u32      node_cap;
  u32     *tab;
  u32      tab_cap;
  HolType *type;
  u32      ntype;
  u32      type_cap;
  HolSym  *sym;
  u32      nsym;
  u32      sym_cap;
  HolTy    o;
  HolTm    tru, fls, neg, conj, disj, imp, iff;
  HolMemo *shift_memo;
  HolMemo *inst_memo;
  HolTm   *sub_memo;
  u32     *sub_stamp;
  u32     *nf_stamp;    // the rewrite rules that a term was found normal for
  u32     *ground;      // the newest rewrite rule with this ground left side
  u8      *chosen;      // choice terms with their axiom instance
  u32      stamp;
  u32      stamps;
  HolTm    bind[HOL_MAX_VAR];
  HolTm    mbind[HOL_MAX_VAR];
  int      bal[HOL_MAX_VAR];
  u64      work;
  u64      work_max;
  u8       over;         // the term or clause at hand passed a limit
  u32      why;          // the source line of the last limit passed
  u8       full;         // no memory left for terms
  // clauses
  const HolCfg      *cfg;
  void             **chunk;
  size_t             chunk_n;
  size_t             bytes;
  HolBuild   *free_build;
  HolClause **clause;
  u32                nclause;
  u32                clause_cap;
  HolSkolem  *skolem;
  u32               *sk_next;
  u32               *sk_bucket;
  u32                nskolem;
  u32                skolem_cap;
  HolRule    *rule;
  u32                nrule;
  u32                rule_cap;
  HolIndex          *sub;      // subsumers by literal
  u32                nsub;
  HolIndex          *atom[2];  // eligible atoms by sign and head
  HolIndex          *eq;       // sides of positive equations by head
  HolIndex          *into;     // subterms of eligible literals by head
  u32                nindex;
  u64               *known;    // hashes of the clauses stored
  u32                nknown;
  u32                known_cap;
  HolHeap            by_weight;
  HolHeap            by_age;
  u32       sine;      // depth of the premise selection, 0 when all are in
  HolInput          *input;
  u32                ninput;
  u32                input_cap;
  HolTm             *pattern;  // abstracted goal literals
  u32                npattern;
  u32                empty;    // the clause that ends the search
  int              (*instances)(Hol *);  // refutes by ground instances
  int              (*stop)(double);
  double             t_stop;
  u8                 show;     // print the given clauses
  u8                 timed;
  u8                 nchoice;
  struct HolUnify   *unify;
  struct HolStep    *step;
  HolBuild          *pending;  // parts of the clause at hand still to work off
  HolBuild          *ready;    // conclusions of the inference at hand
  HolTy              var_ty[2 * 256];
  HolTm              binder[32];
  u32                nbinder;
  u32               *act;      // active clauses
  u32                nact;
  u32                act_cap;
  struct HolSplit   *split;    // NULL when the search does not split
  // counters
  u32 nsplit, nmodel;
  u32 nheld;                   // rewrites held back for their assumptions
  u32 nput, nrewrite, nsubsumed, ndropped, ngiven, nunify;
};

