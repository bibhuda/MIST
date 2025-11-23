/* mist.c -- Minimal MIST runtime + terminal + package helpers
   Build: gcc -std=c99 -O2 -o mist mist.c
   Run: ./mist
   Commands:
     ./mist            -> REPL
     ./mist run file.mist
     ./mist pkg create <pkgname>
     ./mist pkg path
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <errno.h>

#ifdef _WIN32
  #include <direct.h>
  #define MKDIR(p) _mkdir(p)
  #define PATHSEP "\\"
#else
  #include <unistd.h>
  #define MKDIR(p) mkdir(p,0755)
  #define PATHSEP "/"
#endif

/* ---- Utility helpers ---- */

#define BUFSIZE 4096

static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(n + 1);
    if (!buf) { fclose(f); return NULL; }
    fread(buf, 1, n, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

static void *xmalloc(size_t s) {
    void *p = malloc(s);
    if (!p) { fprintf(stderr, "Out of memory\n"); exit(1); }
    return p;
}

/* ---- Simple dynamic string (for parser) ---- */

typedef struct {
    char *s; int len; int cap;
} dstr;
static dstr *dstr_new() { dstr *d = xmalloc(sizeof(dstr)); d->cap=128; d->s = xmalloc(d->cap); d->len=0; d->s[0]=0; return d;}
static void dstr_push(dstr *d, char c) { if(d->len+2 > d->cap) { d->cap*=2; d->s = realloc(d->s, d->cap);} d->s[d->len++]=c; d->s[d->len]=0;}
static void dstr_free(dstr *d){ free(d->s); free(d); }

/* ---- Small token types ---- */

typedef enum { T_EOF, T_NUMBER, T_STRING, T_NAME, T_OP, T_LPAREN, T_RPAREN, T_LBRACE, T_RBRACE, T_SEMI, T_COMMA, T_ASSIGN } TokenType;
typedef struct { TokenType type; char *text; } Token;

typedef struct {
    Token *list; int n, cap; int pos;
} TokenStream;

static TokenStream *ts_new() { TokenStream *t = xmalloc(sizeof(TokenStream)); t->cap=64; t->n=0; t->pos=0; t->list = xmalloc(sizeof(Token)*t->cap); return t;}
static void ts_push(TokenStream *t, Token tok) { if(t->n==t->cap) {t->cap*=2; t->list=realloc(t->list,sizeof(Token)*t->cap);} t->list[t->n++]=tok;}
static Token ts_peek(TokenStream *t) { if(t->pos>=t->n) return (Token){T_EOF,NULL}; return t->list[t->pos];}
static Token ts_next(TokenStream *t) { Token tk = ts_peek(t); if(t->pos < t->n) t->pos++; return tk;}
static int ts_accept(TokenStream *t, TokenType ty) { if(ts_peek(t).type==ty) { ts_next(t); return 1; } return 0; }
static int is_name_char(char c) { return isalnum((unsigned char)c) || c=='_' ;}

/* ---- Lexer ---- */

static void lex_push_str(TokenStream *t, const char *s, TokenType ty) {
    char *c = strdup(s);
    ts_push(t, (Token){ty, c});
}

static TokenStream *lex(const char *src) {
    TokenStream *t = ts_new();
    const char *p = src;
    while (*p) {
        if (*p == '/' && *(p+1) == '/') { while(*p && *p!='\n') p++; continue; }
        if (isspace((unsigned char)*p)) { p++; continue; }
        if (isdigit((unsigned char)*p)) {
            dstr *d = dstr_new();
            while(isdigit((unsigned char)*p)) { dstr_push(d, *p); p++; }
            if (*p=='.') { dstr_push(d, *p); p++; while(isdigit((unsigned char)*p)) { dstr_push(d, *p); p++; } }
            lex_push_str(t, d->s, T_NUMBER); dstr_free(d); continue;
        }
        if (*p == '"') {
            p++; dstr *d = dstr_new();
            while (*p && *p!='"') {
                if (*p == '\\' && *(p+1)) { p++; char esc = *p; if(esc=='n') dstr_push(d,'\n'); else dstr_push(d,esc); p++; continue; }
                dstr_push(d, *p); p++;
            }
            if (*p == '"') p++;
            lex_push_str(t, d->s, T_STRING); dstr_free(d); continue;
        }
        if (is_name_char(*p)) {
            dstr *d = dstr_new();
            while(is_name_char(*p)) { dstr_push(d, *p); p++; }
            lex_push_str(t, d->s, T_NAME); dstr_free(d); continue;
        }
        // operators and punctuation
        if (*p == '+'|| *p=='-'||*p=='*'||*p=='/'||*p=='%'||*p=='<'||*p=='>'||*p=='!'||*p=='=') {
            // handle '==' '!=' '<=' '>='
            char two[3] = {p[0], p[1], 0};
            if ((p[0]=='=' && p[1]=='=') || (p[0]=='!' && p[1]=='=') || (p[0]=='<' && p[1]=='=') || (p[0]=='>' && p[1]=='=')) {
                lex_push_str(t, two, T_OP); p+=2; continue;
            } else {
                char one[2] = {p[0],0}; lex_push_str(t, one, T_OP); p++; continue;
            }
        }
        if (*p == '(') { lex_push_str(t,"(",T_LPAREN); p++; continue; }
        if (*p == ')') { lex_push_str(t,")",T_RPAREN); p++; continue; }
        if (*p == '{') { lex_push_str(t,"{",T_LBRACE); p++; continue; }
        if (*p == '}') { lex_push_str(t,"}",T_RBRACE); p++; continue; }
        if (*p == ';') { lex_push_str(t,";",T_SEMI); p++; continue; }
        if (*p == ',') { lex_push_str(t,",",T_COMMA); p++; continue; }
        if (*p == '=') { lex_push_str(t,"=",T_ASSIGN); p++; continue; }
        // unknown -> skip
        p++;
    }
    return t;
}

/* ---- AST nodes (simple) ---- */

typedef enum { N_PROGRAM, N_NUMBER, N_STRING, N_NAME, N_BINOP, N_ASSIGN, N_PRINT, N_IF, N_WHILE, N_BLOCK, N_CALL, N_FN, N_RETURN, N_IMPORT } NodeType;

typedef struct Node {
    NodeType type;
    char *text;              // for names, strings, op
    long number;             // ints only for simplicity
    struct Node **children;  // array of pointers
    int child_count;
    struct Node *next;
} Node;

static Node *node_new(NodeType t) { Node *n = xmalloc(sizeof(Node)); n->type=t; n->text=NULL; n->number=0; n->children=NULL; n->child_count=0; n->next=NULL; return n; }
static void node_add(Node *n, Node *c) { n->children = realloc(n->children,sizeof(Node*)*(n->child_count+1)); n->children[n->child_count++]=c; }
static void node_free(Node *n) {
    if (!n) return;
    if (n->text) free(n->text);
    for (int i=0;i<n->child_count;i++) node_free(n->children[i]);
    free(n->children); free(n);
}

/* ---- Simple recursive-descent parser ---- */

static int is_op_token(Token *tk, const char *s) {
    return tk->type==T_OP && strcmp(tk->text, s)==0;
}

static Node *parse_expr(TokenStream *t);

static Node *parse_primary(TokenStream *t) {
    Token tk = ts_peek(t);
    if (tk.type == T_NUMBER) {
        ts_next(t);
        Node *n = node_new(N_NUMBER);
        n->number = atol(tk.text);
        return n;
    }
    if (tk.type == T_STRING) {
        ts_next(t);
        Node *n = node_new(N_STRING);
        n->text = strdup(tk.text);
        return n;
    }
    if (tk.type == T_NAME) {
        // could be a call
        ts_next(t);
        if (ts_peek(t).type == T_LPAREN) {
            ts_next(t);
            Node *call = node_new(N_CALL);
            call->text = strdup(tk.text); // function name
            if (ts_peek(t).type != T_RPAREN) {
                call->children = NULL; call->child_count = 0;
                while (1) {
                    Node *arg = parse_expr(t); node_add(call, arg);
                    if (ts_peek(t).type == T_COMMA) { ts_next(t); continue; }
                    break;
                }
            }
            ts_accept(t, T_RPAREN);
            return call;
        }
        Node *n = node_new(N_NAME);
        n->text = strdup(tk.text);
        return n;
    }
    if (tk.type == T_LPAREN) {
        ts_next(t);
        Node *e = parse_expr(t);
        ts_accept(t, T_RPAREN);
        return e;
    }
    return NULL;
}

static Node *parse_unary(TokenStream *t) {
    Token tk = ts_peek(t);
    if (is_op_token(&tk, "-")) { ts_next(t); Node *n = node_new(N_BINOP); n->text = strdup("unary-"); node_add(n, parse_unary(t)); return n; }
    return parse_primary(t);
}

static Node *parse_term(TokenStream *t) {
    Node *left = parse_unary(t);
    while (1) {
        Token tk = ts_peek(t);
        if (tk.type == T_OP && (strcmp(tk.text,"*")==0 || strcmp(tk.text,"/")==0 || strcmp(tk.text,"%")==0)) {
            ts_next(t);
            Node *n = node_new(N_BINOP); n->text = strdup(tk.text);
            node_add(n, left);
            node_add(n, parse_unary(t));
            left = n;
            continue;
        }
        break;
    }
    return left;
}

static Node *parse_expr(TokenStream *t) {
    Node *left = parse_term(t);
    while (1) {
        Token tk = ts_peek(t);
        if (tk.type == T_OP && (strcmp(tk.text,"+")==0 || strcmp(tk.text,"-")==0 || strcmp(tk.text,"==")==0 || strcmp(tk.text,"!=")==0 || strcmp(tk.text,"<")==0 || strcmp(tk.text,">")==0 || strcmp(tk.text,"<=")==0 || strcmp(tk.text,">=")==0)) {
            ts_next(t);
            Node *n = node_new(N_BINOP); n->text = strdup(tk.text);
            node_add(n, left);
            node_add(n, parse_term(t));
            left = n;
            continue;
        }
        break;
    }
    return left;
}

static Node *parse_statement(TokenStream *t);

static Node *parse_block(TokenStream *t) {
    Node *blk = node_new(N_BLOCK);
    ts_accept(t, T_LBRACE);
    while (ts_peek(t).type != T_RBRACE && ts_peek(t).type != T_EOF) {
        Node *s = parse_statement(t);
        if (s) node_add(blk, s);
    }
    ts_accept(t, T_RBRACE);
    return blk;
}

static Node *parse_statement(TokenStream *t) {
    Token tk = ts_peek(t);
    if (tk.type == T_NAME && strcmp(tk.text,"print")==0) {
        ts_next(t);
        ts_accept(t, T_LPAREN);
        Node *n = node_new(N_PRINT);
        node_add(n, parse_expr(t));
        ts_accept(t, T_RPAREN);
        ts_accept(t, T_SEMI);
        return n;
    }
    if (tk.type == T_NAME && strcmp(tk.text,"import")==0) {
        ts_next(t);
        Node *n = node_new(N_IMPORT);
        if (ts_peek(t).type == T_STRING) {
            Token s = ts_next(t);
            n->text = strdup(s.text);
        } else if (ts_peek(t).type == T_NAME) {
            Token s = ts_next(t);
            n->text = strdup(s.text);
        }
        ts_accept(t, T_SEMI);
        return n;
    }
    if (tk.type == T_NAME && strcmp(tk.text,"fn")==0) {
        ts_next(t);
        Token name = ts_next(t);
        Node *fn = node_new(N_FN);
        fn->text = strdup(name.text);
        ts_accept(t, T_LPAREN);
        // params as children of a param-node (string names)
        while (ts_peek(t).type != T_RPAREN) {
            Token p = ts_next(t);
            Node *pn = node_new(N_NAME); pn->text = strdup(p.text); node_add(fn, pn);
            if (ts_peek(t).type == T_COMMA) ts_next(t);
            else break;
        }
        ts_accept(t, T_RPAREN);
        Node *body = parse_block(t);
        node_add(fn, body);
        return fn;
    }
    if (tk.type == T_NAME) {
        // check assignment: NAME = expr ;
        Token nm = ts_next(t);
        if (ts_peek(t).type == T_ASSIGN) {
            ts_next(t);
            Node *n = node_new(N_ASSIGN);
            Node *lhs = node_new(N_NAME); lhs->text = strdup(nm.text);
            node_add(n, lhs);
            node_add(n, parse_expr(t));
            ts_accept(t, T_SEMI);
            return n;
        } else {
            // maybe call or expression starting with name
            t->pos--; // rewind
        }
    }
    if (tk.type == T_LBRACE) {
        return parse_block(t);
    }
    if (tk.type == T_NAME && strcmp(tk.text,"return")==0) {
        ts_next(t);
        Node *r = node_new(N_RETURN);
        if (ts_peek(t).type != T_SEMI) node_add(r, parse_expr(t));
        ts_accept(t, T_SEMI);
        return r;
    }
    if (tk.type == T_NAME && strcmp(tk.text,"if")==0) {
        ts_next(t); ts_accept(t, T_LPAREN);
        Node *cond = parse_expr(t); ts_accept(t, T_RPAREN);
        Node *thenb = parse_block(t);
        Node *n = node_new(N_IF); node_add(n, cond); node_add(n, thenb);
        if (ts_peek(t).type == T_NAME && strcmp(ts_peek(t).text,"else")==0) {
            ts_next(t); Node *elseb = parse_block(t); node_add(n, elseb);
        }
        return n;
    }
    if (tk.type == T_NAME && strcmp(tk.text,"while")==0) {
        ts_next(t); ts_accept(t, T_LPAREN);
        Node *cond = parse_expr(t); ts_accept(t, T_RPAREN);
        Node *body = parse_block(t);
        Node *n = node_new(N_WHILE); node_add(n, cond); node_add(n, body);
        return n;
    }
    // expression statement
    Node *e = parse_expr(t);
    ts_accept(t, T_SEMI);
    return e;
}

/* ---- Runtime values and environment (very small) ---- */

typedef enum { V_INT, V_STR, V_FN, V_NULL } ValType;
typedef struct Value {
    ValType type;
    long i;
    char *s;
    Node *fnnode; // for functions (AST node)
    struct EnvEntry *closure; // not implementing closures deeply in this tiny version
} Value;

typedef struct EnvEntry { char *name; Value val; struct EnvEntry *next; } EnvEntry;
typedef struct Env { EnvEntry *head; } Env;

static Env *env_new() { Env *e = xmalloc(sizeof(Env)); e->head = NULL; return e; }
static void env_set(Env *e, const char *name, Value v) {
    for (EnvEntry *it=e->head; it; it=it->next) if (strcmp(it->name,name)==0) { 
        if (it->val.type==V_STR && it->val.s) free(it->val.s);
        it->val = v; return;
    }
    EnvEntry *en = xmalloc(sizeof(EnvEntry)); en->name = strdup(name); en->val = v; en->next = e->head; e->head = en;
}
static int env_get(Env *e, const char *name, Value *out) {
    for (EnvEntry *it=e->head; it; it=it->next) if (strcmp(it->name,name)==0) { *out = it->val; return 1; }
    return 0;
}

/* ---- Evaluator ---- */

static Value make_null() { Value v; v.type = V_NULL; v.i = 0; v.s = NULL; v.fnnode = NULL; v.closure = NULL; return v; }
static Value make_int(long x) { Value v; v.type = V_INT; v.i = x; v.s = NULL; v.fnnode = NULL; v.closure = NULL; return v; }
static Value make_str_c(const char *s) { Value v; v.type = V_STR; v.s = strdup(s); v.i = 0; v.fnnode = NULL; v.closure = NULL; return v; }
static Value make_fn(Node *fn) { Value v; v.type = V_FN; v.fnnode = fn; v.s = NULL; v.i = 0; v.closure = NULL; return v; }

static int is_truthy(Value v) {
    if (v.type == V_NULL) return 0;
    if (v.type == V_INT) return v.i != 0;
    if (v.type == V_STR) return v.s && v.s[0];
    if (v.type == V_FN) return 1;
    return 0;
}

/* Forward */
static Value eval_node(Node *n, Env *env);

static Value eval_binop(Node *n, Env *env) {
    Node *a = n->children[0], *b = n->children[1];
    Value A = eval_node(a, env);
    Value B = eval_node(b, env);
    if (strcmp(n->text, "+") == 0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i + B.i);
        if (A.type==V_STR && B.type==V_STR) { char tmp[BUFSIZE]; snprintf(tmp,BUFSIZE,"%s%s",A.s,B.s); return make_str_c(tmp);}
        if (A.type==V_STR && B.type==V_INT) { char tmp[BUFSIZE]; snprintf(tmp,BUFSIZE,"%s%ld",A.s,B.i); return make_str_c(tmp); }
        if (A.type==V_INT && B.type==V_STR) { char tmp[BUFSIZE]; snprintf(tmp,BUFSIZE,"%ld%s",A.i,B.s); return make_str_c(tmp); }
    } else if (strcmp(n->text, "-")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i - B.i);
    } else if (strcmp(n->text, "*")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i * B.i);
    } else if (strcmp(n->text, "/")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i / B.i);
    } else if (strcmp(n->text, "%")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i % B.i);
    } else if (strcmp(n->text, "==")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i == B.i);
        if (A.type==V_STR && B.type==V_STR) return make_int(strcmp(A.s,B.s)==0);
    } else if (strcmp(n->text, "!=")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i != B.i);
        if (A.type==V_STR && B.type==V_STR) return make_int(strcmp(A.s,B.s)!=0);
    } else if (strcmp(n->text, "<")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i < B.i);
    } else if (strcmp(n->text, ">")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i > B.i);
    } else if (strcmp(n->text, "<=")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i <= B.i);
    } else if (strcmp(n->text, ">=")==0) {
        if (A.type==V_INT && B.type==V_INT) return make_int(A.i >= B.i);
    } else if (strcmp(n->text, "unary-")==0) {
        if (A.type==V_INT) return make_int(-A.i);
    }
    return make_null();
}

static Value call_function(Value fnval, Node *callnode, Env *env) {
    if (fnval.type == V_FN) {
        Node *fn = fnval.fnnode;
        int paramcount = fn->child_count - 1;
        Env *local = env_new();
        for (int i=0;i<paramcount;i++) {
            if (i < callnode->child_count) {
                Value arg = eval_node(callnode->children[i], env);
                env_set(local, fn->children[i]->text, arg);
            } else env_set(local, fn->children[i]->text, make_null());
        }
        Value res = make_null();
        Node *body = fn->children[fn->child_count-1];
        for (int k=0;k<body->child_count;k++) {
            Node *st = body->children[k];
            if (st->type == N_RETURN) {
                if (st->child_count) { res = eval_node(st->children[0], local); }
                else res = make_null();
                break;
            } else {
                eval_node(st, local);
            }
        }
        return res;
    }
    return make_null();
}

static Value eval_node(Node *n, Env *env) {
    if (!n) return make_null();
    switch (n->type) {
        case N_NUMBER: return make_int(n->number);
        case N_STRING: return make_str_c(n->text ? n->text : "");
        case N_NAME: { Value v; if (env_get(env, n->text, &v)) return v; return make_null(); }
        case N_BINOP: return eval_binop(n, env);
        case N_ASSIGN: {
            char *name = n->children[0]->text;
            Value v = eval_node(n->children[1], env);
            env_set(env, name, v);
            return v;
        }
        case N_PRINT: {
            Value v = eval_node(n->children[0], env);
            if (v.type==V_INT) printf("%ld\n", v.i);
            else if (v.type==V_STR) printf("%s\n", v.s);
            else printf("<null>\n");
            return make_null();
        }
        case N_IF: {
            Value cond = eval_node(n->children[0], env);
            if (is_truthy(cond)) {
                return eval_node(n->children[1], env);
            } else {
                if (n->child_count > 2) return eval_node(n->children[2], env);
            }
            return make_null();
        }
        case N_WHILE: {
            while (is_truthy(eval_node(n->children[0], env))) {
                eval_node(n->children[1], env);
            }
            return make_null();
        }
        case N_BLOCK: {
            for (int i=0;i<n->child_count;i++) eval_node(n->children[i], env);
            return make_null();
        }
        case N_CALL: {
            Value callee;
            if (!env_get(env, n->text, &callee)) {
                if (strcmp(n->text,"print")==0) {
                    for (int i=0;i<n->child_count;i++) {
                        Value a = eval_node(n->children[i], env);
                        if (a.type==V_INT) printf("%ld", a.i);
                        else if (a.type==V_STR) printf("%s", a.s);
                        if (i < n->child_count-1) printf(" ");
                    }
                    printf("\n");
                    return make_null();
                } else {
                    return make_null();
                }
            }
            return call_function(callee, n, env);
        }
        case N_FN: {
            Value v = make_fn(n);
            env_set(env, n->text, v);
            return v;
        }
        case N_RETURN: {
            return make_null();
        }
        case N_IMPORT: {
            return make_null();
        }
        default: return make_null();
    }
}

/* ---- Module loader and simple package manager ---- */

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static char *homedir() {
    char *h = getenv("HOME");
    if (!h) h = ".";
    return h;
}

static char *joinpath(const char *a, const char *b) {
    char *res = xmalloc(strlen(a) + strlen(b) + 4);
    sprintf(res, "%s%s%s", a, PATHSEP, b);
    return res;
}

static char *resolve_import_path(const char *name) {
    if (file_exists(name)) return strdup(name);
    char buf[1024];
    snprintf(buf, sizeof(buf), "%s.mist", name);
    if (file_exists(buf)) return strdup(buf);
    char *mp = getenv("MIST_PATH");
    if (mp) {
        char *copy = strdup(mp);
        char *tok = strtok(copy, ":");
        while (tok) {
            char *cand = joinpath(tok, buf);
            if (file_exists(cand)) { free(copy); return cand; }
            free(cand);
            tok = strtok(NULL, ":");
        }
        free(copy);
    }
    char *base = joinpath(homedir(), ".mist");
    char *pkgdir = joinpath(base, "pkg");
    free(base);
    char *p1 = joinpath(pkgdir, name);
    char *mainf = joinpath(p1, "main.mist");
    free(p1); free(pkgdir);
    if (file_exists(mainf)) return mainf;
    free(mainf);
    return NULL;
}

static void pkg_create(const char *pkgname) {
    char *base = joinpath(homedir(), ".mist");
    char *pkgdir = joinpath(base, "pkg");
    MKDIR(base); MKDIR(pkgdir);
    char *p = joinpath(pkgdir, pkgname);
    if (MKDIR(p) != 0 && errno != EEXIST) { fprintf(stderr, "Failed to create package dir\n"); free(p); free(pkgdir); free(base); return; }
    char *mainf = joinpath(p, "main.mist");
    if (!file_exists(mainf)) {
        FILE *f = fopen(mainf, "w");
        if (f) {
            fprintf(f, "// %s package main\nprint(\"Hello from %s package\");\n", pkgname, pkgname);
            fclose(f);
            printf("Created package %s at %s\n", pkgname, mainf);
        } else {
            fprintf(stderr, "Cannot create file %s\n", mainf);
        }
    } else printf("Package already exists at %s\n", mainf);
    free(mainf); free(p); free(pkgdir); free(base);
}

/* ---- Top-level runner ---- */

static void exec_script(const char *path, Env *env);

static void handle_imports_and_exec(Node *prog, const char *basepath, Env *env) {
    for (int i=0;i<prog->child_count;i++) {
        Node *st = prog->children[i];
        if (st->type == N_IMPORT) {
            char *name = st->text;
            char *p = resolve_import_path(name);
            if (!p) {
                fprintf(stderr, "MIST import: could not resolve %s\n", name);
            } else {
                exec_script(p, env);
                free(p);
            }
        } else {
        }
    }
    for (int i=0;i<prog->child_count;i++) {
        Node *st = prog->children[i];
        if (st->type != N_IMPORT) eval_node(st, env);
    }
}

static Node *parse_source_all(const char *src) {
    TokenStream *ts = lex(src);
    Node *prog = node_new(N_BLOCK);
    while (ts_peek(ts).type != T_EOF) {
        Node *st = parse_statement(ts);
        if (st) node_add(prog, st);
        else break;
    }
    for (int i=0;i<ts->n;i++) free(ts->list[i].text);
    free(ts->list); free(ts);
    return prog;
}

static void exec_script(const char *path, Env *env) {
    char *src = read_file(path);
    if (!src) { fprintf(stderr, "Cannot read file %s\n", path); return; }
    Node *prog = parse_source_all(src);
    free(src);
    handle_imports_and_exec(prog, path, env);
    node_free(prog);
}

/* ---- REPL ---- */

static void repl_loop() {
    printf("MIST terminal — welcome!\nType 'exit' to quit. Use ';' at line end for statements.\n");
    Env *env = env_new();
    while (1) {
        printf("MIST> ");
        fflush(stdout);
        char buf[BUFSIZE];
        if (!fgets(buf, sizeof(buf), stdin)) break;
        char *ln = buf;
        while (*ln && isspace((unsigned char)*ln)) ln++;
        if (strncmp(ln, "exit",4)==0) break;
        Node *prog = parse_source_all(ln);
        for (int i=0;i<prog->child_count;i++) {
            Node *st = prog->children[i];
            if (st->type == N_IMPORT) {
                char *name = st->text;
                char *p = resolve_import_path(name);
                if (!p) fprintf(stderr, "import: cannot resolve %s\n", name);
                else { exec_script(p, env); free(p); }
            } else {
                eval_node(st, env);
            }
        }
        node_free(prog);
    }
}

/* ---- Main and CLI ---- */

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "pkg")==0) {
        if (argc >= 3 && strcmp(argv[2], "create")==0 && argc >= 4) {
            pkg_create(argv[3]); return 0;
        }
        if (argc >= 3 && strcmp(argv[2], "path")==0) {
            char *base = joinpath(homedir(), ".mist");
            char *pkgdir = joinpath(base, "pkg");
            printf("%s\n", pkgdir);
            free(pkgdir); free(base);
            return 0;
        }
        printf("MIST pkg commands:\n  pkg create <name>\n  pkg path\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "run")==0 && argc >= 3) {
        const char *path = argv[2];
        if (!file_exists(path)) { fprintf(stderr, "File not found: %s\n", path); return 1; }
        Env *env = env_new();
        exec_script(path, env);
        return 0;
    }
    repl_loop();
    return 0;
}

