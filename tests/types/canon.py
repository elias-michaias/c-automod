"""Canonical C types for clang's declarations. The oracle gives each declaration's type as a string in C's own
syntax; this reads that string, resolves every typedef name through the dump's TypedefDecl nodes, and prints one
canonical form, so two spellings of the same type compare equal:

    int, signed int                       -> int
    const char *                          -> ptr(const(char))
    size_t (the typedef of unsigned long) -> unsigned long
    int (*)[3]                            -> ptr(arr(3,int))
    void (int, ...)                       -> fn(int,...)->void
    struct point (tag)                    -> struct point
    struct (unnamed struct at a.h:3:9)    -> struct @a.h:3

Qualifiers on a non-pointer print as a prefix form: const(int). A parameter's top-level qualifiers and array
or function type decay, as in C's function-type rules. Unknown spellings raise, so a gap shows as a list."""
import json
import re
import subprocess
import sys

QUALS = {'const', 'volatile', 'restrict', '__restrict', '__restrict__', '_Atomic'}
# nullability is clang's sugar on a pointer: C's type compatibility doesn't see it
IGNORED = {'_Nonnull', '_Nullable', '_Null_unspecified', '__nonnull', '__nullable'}
BUILTIN = {'void', 'char', 'short', 'int', 'long', 'float', 'double', 'signed', 'unsigned', '_Bool',
           '_Complex', '_Imaginary', '__int128', '__float128', '__bf16', '_Float16',
           '__fp16', '_Decimal32', '_Decimal64', '_Decimal128'}
TAGS = {'struct', 'union', 'enum'}
ANON = re.compile(r'\((?:unnamed|anonymous)(?: (?:struct|union|enum))? at ([^)]*)\)')
TOKEN = re.compile(r'\s*(?:(\((?:unnamed|anonymous)(?: (?:struct|union|enum))? at [^)]*\))|'
                   r'([A-Za-z_][A-Za-z_0-9]*)|(\.\.\.)|(\d+)|(\S))')


class Unknown(Exception):
    pass


# the size of each builtin scalar, on x86-64 LP64, which vector_size's sizeof needs
SCALAR = {'char': 1, 'signed char': 1, 'unsigned char': 1, '_Bool': 1, 'short': 2, 'unsigned short': 2,
          'int': 4, 'unsigned int': 4, 'float': 4, 'long': 8, 'unsigned long': 8, 'long long': 8,
          'unsigned long long': 8, 'double': 8, 'long double': 16, '__int128': 16,
          'unsigned __int128': 16, '__float128': 16, '_Float16': 2, '__fp16': 2, '__bf16': 2}


def tokenize(text):
    toks, pos = [], 0
    while pos < len(text):
        m = TOKEN.match(text, pos)
        if not m or m.end() == pos:
            if text[pos:].strip() == '':
                break
            raise Unknown(f'cannot tokenize {text!r} at {pos}')
        pos = m.end()
        if m.group(1):
            toks.append(('anon', m.group(1)))
        elif m.group(2):
            toks.append(('id', m.group(2)))
        elif m.group(3):
            toks.append(('punct', '...'))
        elif m.group(4):
            toks.append(('num', int(m.group(4))))
        else:
            toks.append(('punct', m.group(5)))
    return toks


def builtin_name(words):
    """Clang's spelling of the arithmetic type named by these keywords, in one canonical order."""
    w = list(words)
    cplx = '_Complex' in w
    w = [x for x in w if x != '_Complex']
    if '_Imaginary' in w:
        raise Unknown('_Imaginary')
    unsigned = 'unsigned' in w
    signed = 'signed' in w
    longs = w.count('long')
    base = None
    if '__int128' in w:
        base = 'unsigned __int128' if unsigned else '__int128'
    elif 'char' in w:
        base = 'unsigned char' if unsigned else ('signed char' if signed else 'char')
    elif 'short' in w:
        base = 'unsigned short' if unsigned else 'short'
    elif 'double' in w:
        base = 'long double' if longs else 'double'
    elif 'float' in w or 'void' in w or '_Bool' in w:
        base = next(x for x in ('float', 'void', '_Bool') if x in w)
    elif longs == 2:
        base = 'unsigned long long' if unsigned else 'long long'
    elif longs == 1:
        base = 'unsigned long' if unsigned else 'long'
    elif w and set(w) <= {'int', 'signed', 'unsigned'}:
        base = 'unsigned int' if unsigned else 'int'
    elif not w and (unsigned or signed):
        base = 'unsigned int' if unsigned else 'int'
    else:
        base = ' '.join(w)
    if cplx:
        return '_Complex ' + base
    return base


class Parser:
    def __init__(self, toks, typedefs):
        self.t = toks
        self.i = 0
        self.td = typedefs

    def peek(self, k=0):
        j = self.i + k
        return self.t[j] if j < len(self.t) else ('end', None)

    def take(self):
        tok = self.peek()
        self.i += 1
        return tok

    def expect(self, text):
        tok = self.take()
        if tok[1] != text:
            raise Unknown(f'expected {text!r}, found {tok[1]!r}')

    def attribute_vector(self):
        """The bytes of a __vector_size__ in the attribute that follows, or None. The attribute's own parentheses
        are consumed; the expression is NUM * sizeof(TYPE) and such, which is evaluated here."""
        self.take()  # __attribute__
        self.expect('(')
        depth, inner = 1, []
        while depth:
            tok = self.take()
            if tok == ('end', None):
                raise Unknown('unclosed attribute')
            if tok == ('punct', '('):
                depth += 1
            elif tok == ('punct', ')'):
                depth -= 1
            if depth:
                inner.append(tok)
        for i, tok in enumerate(inner):
            if tok in (('id', '__vector_size__'), ('id', 'vector_size')) and i + 1 < len(inner) and \
                    inner[i + 1] == ('punct', '('):
                depth, j, expr = 0, i + 2, []
                while j < len(inner):
                    t = inner[j]
                    if t == ('punct', '(') and False:
                        pass
                    if t == ('punct', ')') and depth == 0:
                        break
                    if t == ('punct', '('):
                        depth += 1
                    elif t == ('punct', ')'):
                        depth -= 1
                    expr.append(t)
                    j += 1
                return self.vector_bytes(expr)
        return None

    def vector_bytes(self, toks):
        parts = []
        i = 0
        while i < len(toks):
            kind, val = toks[i]
            if kind == 'num':
                parts.append(str(val))
            elif kind == 'id' and val == 'sizeof':
                # sizeof ( TYPE )
                depth, j, inner = 0, i + 2, []
                while j < len(toks) and not (toks[j] == ('punct', ')') and depth == 0):
                    if toks[j] == ('punct', '('):
                        depth += 1
                    elif toks[j] == ('punct', ')'):
                        depth -= 1
                    inner.append(toks[j])
                    j += 1
                name = canon(Parser(inner, {}).type_name(), {}, {})
                if name not in SCALAR:
                    raise Unknown(f'sizeof {name}')
                parts.append(str(SCALAR[name]))
                i = j
            elif kind == 'punct' and val in '*+-/()':
                parts.append(val)
            else:
                raise Unknown(f'vector_size expression {toks[i]}')
            i += 1
        return eval(' '.join(parts), {'__builtins__': {}}, {})

    def specifiers(self):
        quals, words, base = set(), [], None
        vector = None
        while True:
            kind, val = self.peek()
            if kind == 'id' and val in ('__attribute__', '__attribute') and self.peek(1) == ('punct', '('):
                bytes_ = self.attribute_vector()
                if bytes_ is not None:
                    vector = bytes_
            elif kind == 'id' and val in IGNORED:
                self.take()
            elif kind == 'id' and val == '_Atomic' and self.peek(1) == ('punct', '('):
                # _Atomic(type) names a type, unlike the _Atomic qualifier
                self.take()
                self.take()
                base = self.type_name()
                self.expect(')')
                quals.add('_Atomic')
            elif kind == 'id' and val in QUALS:
                quals.add(val.replace('__restrict__', 'restrict').replace('__restrict', 'restrict'))
                self.take()
            elif kind == 'id' and val in BUILTIN:
                words.append(val)
                self.take()
            elif kind == 'id' and val in TAGS:
                self.take()
                nk, nv = self.take()
                if nk == 'id':
                    base = ('tag', val, nv)
                elif nk == 'anon':
                    loc = ANON.match(nv).group(1)
                    path, line, _col = loc.rsplit(':', 2)
                    base = ('tag', val, '@' + path.split('/')[-1] + ':' + line)
                else:
                    raise Unknown(f'tag without a name: {val}')
            elif kind == 'id' and val == 'bool' and 'bool' not in self.td and base is None and not words:
                # stdbool's bool is a macro for _Bool, so clang's spelling of it has no typedef
                words.append('_Bool')
                self.take()
            elif kind == 'id' and base is None and not words:
                base = ('td', val)
                self.take()
            else:
                break
        if base is None:
            if not words and not quals:
                raise Unknown('no type specifier')
            base = ('builtin', builtin_name(words) if words else 'int')
        if vector is not None:
            if base[0] != 'builtin' or base[1] not in SCALAR or vector % SCALAR[base[1]]:
                raise Unknown('vector of something that is not a scalar')
            base = ('vec', vector // SCALAR[base[1]], base)
        return quals, base

    def qualify(self, t, quals):
        return ('q', frozenset(quals), t) if quals else t

    def type_name(self):
        quals, base = self.specifiers()
        return self.declarator(self.qualify(base, quals))

    def declarator(self, t):
        while self.peek() == ('punct', '*'):
            self.take()
            qs = set()
            while self.peek()[0] == 'id' and self.peek()[1] in QUALS | IGNORED:
                word = self.take()[1]
                if word not in IGNORED:
                    qs.add(word.replace('__restrict__', 'restrict').replace('__restrict', 'restrict'))
            t = self.qualify(('ptr', t), qs)
        if self.peek() == ('punct', '(') and self.peek(1) in (('punct', '*'), ('punct', '(')):
            self.take()
            start = self.i
            depth = 1
            while depth:
                tok = self.take()
                if tok == ('end', None):
                    raise Unknown('unclosed declarator')
                if tok == ('punct', '('):
                    depth += 1
                elif tok == ('punct', ')'):
                    depth -= 1
            inner = self.t[start:self.i - 1]
            t2 = self.suffixes(t)
            return Parser(inner, self.td).declarator(t2)
        return self.suffixes(t)

    def suffixes(self, t):
        items = []
        while True:
            if self.peek() == ('punct', '['):
                self.take()
                n = None
                if self.peek()[0] == 'num':
                    n = self.take()[1]
                elif self.peek()[0] != 'punct':
                    raise Unknown('array size is an expression')
                self.expect(']')
                items.append(('arr', n))
            elif self.peek() == ('punct', '('):
                self.take()
                params, variadic, proto = [], False, True
                if self.peek() == ('punct', ')'):
                    proto = False
                elif self.peek() == ('id', 'void') and self.peek(1) == ('punct', ')'):
                    self.take()
                else:
                    while True:
                        if self.peek() == ('punct', '...'):
                            self.take()
                            variadic = True
                            break
                        params.append(self.type_name())
                        if self.peek() == ('punct', ','):
                            self.take()
                            continue
                        break
                self.expect(')')
                items.append(('fn', tuple(params), variadic, proto))
            else:
                break
        for item in reversed(items):
            if item[0] == 'arr':
                t = ('arr', item[1], t)
            else:
                t = ('fn', item[1], item[2], item[3], t)
        return t


def resolve(name, td, cache, stack):
    if name in cache:
        return cache[name]
    if name in stack:
        raise Unknown(f'typedef cycle through {name}')
    if name not in td:
        raise Unknown(f'unknown type name {name}')
    t = Parser(tokenize(td[name]), td).type_name()
    cache[name] = t
    return t


def canon(t, td, cache, top=False):
    kind = t[0]
    if kind == 'builtin':
        return t[1]
    if kind == 'tag':
        return f'{t[1]} {t[2]}'
    if kind == 'td':
        return canon(resolve(t[1], td, cache, set()), td, cache)
    if kind == 'q':
        quals = ' '.join(sorted(t[1]))
        inner = t[2]
        return f'{quals}({canon(inner, td, cache)})'
    if kind == 'ptr':
        return f'ptr({canon(t[1], td, cache)})'
    if kind == 'vec':
        return f'vector({t[1]},{canon(t[2], td, cache)})'
    if kind == 'arr':
        return f'arr({"?" if t[1] is None else t[1]},{canon(t[2], td, cache)})'
    if kind == 'fn':
        params, variadic, proto, ret = t[1], t[2], t[3], t[4]
        ps = [canon(adjust(p, td, cache), td, cache) for p in params]
        if variadic:
            ps.append('...')
        head = 'fn' if proto else 'fnu'
        return f'{head}({",".join(ps)})->{canon(ret, td, cache)}'
    raise Unknown(f'kind {kind}')


def adjust(t, td, cache):
    """A parameter's type after C's adjustments: its top-level qualifiers go, an array becomes a pointer, and
    a function becomes a pointer to one. Typedef names are followed, since an array typedef decays too."""
    while t[0] in ('q', 'td'):
        t = t[2] if t[0] == 'q' else resolve(t[1], td, cache, set())
    if t[0] == 'arr':
        return ('ptr', t[2])
    if t[0] == 'fn':
        return ('ptr', t)
    return t


ATTRIBUTE = re.compile(r'__attribute__\s*\(\([^()]*\)\)')


def canonical(text, td, cache):
    text = ATTRIBUTE.sub(' ', text)  # an attribute doesn't change a type's identity
    # an anonymous member's type is named by its owner, as in `union rusage::(anonymous at ...)`: the owner is not part of it
    text = re.sub(r'\w+::(?=\((?:unnamed|anonymous)\b)', '', text)
    p = Parser(tokenize(text), td)
    t = p.type_name()
    if p.peek() != ('end', None):
        raise Unknown(f'trailing {p.peek()} in {text!r}')
    return canon(t, td, cache)


DECLS = ('FunctionDecl', 'VarDecl', 'ParmVarDecl', 'FieldDecl', 'TypedefDecl')


def declarations(root):
    """The typed declarations of one dump, as (file, line, col, kind, name, canonical type). Unknown spellings
    are returned as ('unknown', text) so they can be counted."""
    td = typedef_table(root)
    cache = {}
    rows, gaps = [], []
    for node, state, implicit, _body, _exp in walk(root):
        if implicit:
            continue
        kind = node.get('kind')
        if kind not in DECLS or 'type' not in node or 'qualType' not in node['type']:
            continue
        text = node['type']['qualType']
        try:
            c = canonical(text, td, cache)
        except Unknown as e:
            gaps.append((node.get('name', '?'), text, str(e)))
            continue
        rows.append((state['file'], state['line'], state['col'], kind, node.get('name', ''), c))
    return rows, gaps


def typedef_table(root):
    """Typedef name -> the type it names, as C spells it. A TypedefDecl gives it; a type that is just a typedef
    name also carries its desugared form, which covers the names the dump doesn't declare (clang's internal
    __size_t, for one). A declaration wins over a use."""
    td = {}
    for node, _loc, _implicit, _body, _exp in walk(root):
        t = node.get('type', {})
        if node.get('kind') == 'TypedefDecl' and 'name' in node and 'qualType' in t:
            td[node['name']] = t['qualType']
        q, d = t.get('qualType', ''), t.get('desugaredQualType')
        if d and re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', q) and q not in td:
            td[q] = d
    return td


def apply_loc(state, loc):
    if 'file' in loc:
        state['file'] = loc['file']
    if 'line' in loc:
        state['line'] = loc['line']
    if 'col' in loc:
        state['col'] = loc['col']


def visit_loc(state, loc):
    """Clang writes a location's file, line and column only when one differs from the last location it wrote,
    and it writes a node's `loc`, then its range's begin and end, in that order. So the state runs through the
    whole dump in that order. Returns the node's own location: the spelling, for a macro expansion."""
    if not loc:
        return {'file': None, 'line': None, 'col': None}
    if 'spellingLoc' in loc or 'expansionLoc' in loc:
        if 'spellingLoc' in loc:
            apply_loc(state, loc['spellingLoc'])
        own = dict(state)
        if 'expansionLoc' in loc:
            apply_loc(state, loc['expansionLoc'])
        return own
    apply_loc(state, loc)
    return dict(state)


def walk(root, state=None):
    """Pre-order nodes in clang's dump order. Each comes with: its own place (its loc, or for an expression, the
    start of its range, which clang gives it no loc for); whether it's outside the file scope (implicit, or in a
    function body); whether it's inside a function body; and its place as the user's text shows it, which is the
    expansion site for a token a macro produced. Clang's implicit nodes still move the location state."""
    state = state if state is not None else {'file': None, 'line': None, 'col': None}
    stack = [(root, False, False)]
    while stack:
        node, outside, in_body = stack.pop()
        has_loc = 'loc' in node
        own = visit_loc(state, node.get('loc', {}))
        rng = node.get('range', {})
        begin_raw = rng.get('begin', {})
        begin = visit_loc(state, begin_raw)
        exp = None
        if 'spellingLoc' in begin_raw and 'expansionLoc' in begin_raw:
            exp = dict(state)
            apply_loc(exp, begin_raw['expansionLoc'])
        visit_loc(state, rng.get('end', {}))
        if not has_loc:
            # an expression has no loc of its own in clang's dump: its place is the start of its range
            own = begin
        if exp is None:
            exp = own
        outside = outside or bool(node.get('isImplicit'))
        yield node, own, outside, in_body, exp
        body = node.get('kind') == 'CompoundStmt'
        # an array's initializers are listed under array_filler, which clang's dump writes before inner
        children = node.get('array_filler', []) + node.get('inner', [])
        stack.extend((child, outside or body, in_body or body) for child in reversed(children))


def dump(args, source):
    out = subprocess.run(['clang', '-Xclang', '-ast-dump=json', '-fsyntax-only', *args, source],
                         capture_output=True, text=True, check=False)
    if out.returncode not in (0, 1):
        raise RuntimeError(out.stderr[:400])
    return json.loads(out.stdout)


if __name__ == '__main__':
    root = dump(sys.argv[1:-1], sys.argv[-1])
    rows, gaps = declarations(root)
    print(len(rows), 'declarations canonical;', len(gaps), 'gaps')
    for g in gaps[:10]:
        print('  gap', g)
    for r in rows[:6]:
        print(' ', r)


EXPR_SUFFIXES = ('Expr', 'Operator', 'Literal')


def expression_rows(root, cache, td):
    """The expression nodes inside function bodies: (file, line, col, kind, '', canonical type). A node's place is
    the start of its range, since clang's dump gives expressions no loc of their own."""
    rows = []
    for node, _loc, _outside, in_body, place in walk(root):
        kind = node.get('kind', '')
        if not in_body or node.get('isImplicit') or not kind.endswith(EXPR_SUFFIXES):
            continue
        t = node.get('type', {}).get('qualType')
        if t == '<builtin fn type>':
            # a builtin's use: the dump gives no type, but its declaration does
            t = node.get('referencedDecl', {}).get('type', {}).get('qualType')
        if t is None or t == 'NULL TYPE' or not place.get('file'):  # clang leaves a static assert's message untyped
            continue
        try:
            c = canonical(t, td, cache)
        except Unknown as e:
            rows.append((place['file'], place['line'], place['col'] or 0, kind, '', f'?{e}'))
            continue
        rows.append((place['file'], place['line'], place['col'] or 0, kind, '', c))
    return rows
