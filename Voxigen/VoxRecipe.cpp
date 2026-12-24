#include "include/VoxRecipe.hpp"

#include <algorithm>
#include <stdexcept>

#include "include/VoxMaterial.hpp"

namespace voxigen
{
    namespace
    {
        constexpr int MAP = 128; // Automata live on a square this wide, which wraps round

        enum Code_ : uint8_t
        {
            Number, X, Y, Z,
            Add, Subtract, Times, Divide, Rest, Less, More, LessSame, MoreSame, Same, Differs, And, Or, Not, Minus,
            On, Pick, Least, Most, Size
        };

        // Whole numbers that wrap instead of overflowing, so that every device agrees
        int32_t wrap(int64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v)); }
        int32_t down(int32_t a, int32_t b) // Division that always rounds down. Nothing goes in by none: 0.
        {
            if (b == 0)
                return 0;
            const int64_t q = static_cast<int64_t>(a) / b;
            return wrap(q - ((a % static_cast<int64_t>(b) != 0) && ((a < 0) != (b < 0))));
        }
        int32_t rest(int32_t a, int32_t b) { return b == 0 ? 0 : wrap(a - static_cast<int64_t>(down(a, b)) * b); }

        // Noise that follows the majority around it until it settles into blots
        std::vector<bool> blots(uint32_t seed, int percent, int steps)
        {
            std::vector<bool> now(MAP * MAP), next(MAP * MAP);
            for (int i = 0; i < MAP * MAP; ++i)
            {
                seed = seed * 1664525 + 1013904223;
                now[i] = static_cast<int>((seed >> 16) % 100) < percent;
            }
            for (int step = 0; step < steps; ++step)
            {
                for (int y = 0; y < MAP; ++y)
                    for (int x = 0; x < MAP; ++x)
                    {
                        int sum = 0;
                        for (int j = -1; j <= 1; ++j)
                            for (int i = -1; i <= 1; ++i)
                                sum += now[((y + j) & (MAP - 1)) * MAP + ((x + i) & (MAP - 1))];
                        next[y * MAP + x] = sum >= 5;
                    }
                now.swap(next);
            }
            return now;
        }
        // One of the 256 elementary rules, each row growing from the one before
        std::vector<bool> stripes(int rule)
        {
            std::vector<bool> out(MAP * MAP);
            out[MAP / 2] = true;
            for (int y = 1; y < MAP; ++y)
                for (int x = 0; x < MAP; ++x)
                {
                    const auto above = [&](int i) { return static_cast<int>(out[(y - 1) * MAP + ((x + i) & (MAP - 1))]); };
                    out[y * MAP + x] = rule >> (above(-1) * 4 + above(0) * 2 + above(1)) & 1;
                }
            return out;
        }

        const std::vector<std::string> VERBS{"world", "let", "grow", "rule", "origin", "box", "ball", "tube", "carve", "repeat", "make", "put", "end", "person", "stand", "walk", "grill"};
    }

    const std::vector<std::string> &Recipe::materials()
    {
        static const std::vector<std::string> names{
            "air", "amber", "butter", "berry", "rose", "teal", "mint", "cream", "icing", "red", "plate", "ink", "matcha", "chocolate", "stone", "paper",
            "crystal1", "crystal2", "crystal3", "crystal4", "crystal5", "crystal6", "crystal7", "skin", "hair", "denim", "steel", "wood", "glass"};
        return names;
    }
    const std::vector<std::string> &Recipe::looks()
    {
        static const std::vector<std::string> names{"manager", "trucker", "student", "cowboy"};
        return names;
    }

    int32_t Recipe::run(const Code &code, int x, int y, int z, const std::vector<std::vector<bool>> &maps)
    {
        std::array<int32_t, 64> stack; // The reader has checked that this is enough
        int top = 0;
        for (const Op &op : code)
        {
            const auto two = [&](auto f) { --top; stack[top - 1] = f(stack[top - 1], stack[top]); };
            switch (op.code)
            {
            case Number: stack[top++] = op.value; break;
            case X: stack[top++] = x; break;
            case Y: stack[top++] = y; break;
            case Z: stack[top++] = z; break;
            case Add: two([](int64_t a, int64_t b) { return wrap(a + b); }); break;
            case Subtract: two([](int64_t a, int64_t b) { return wrap(a - b); }); break;
            case Times: two([](int64_t a, int64_t b) { return wrap(a * b); }); break;
            case Divide: two(down); break;
            case Rest: two(rest); break;
            case Less: two([](int a, int b) { return a < b; }); break;
            case More: two([](int a, int b) { return a > b; }); break;
            case LessSame: two([](int a, int b) { return a <= b; }); break;
            case MoreSame: two([](int a, int b) { return a >= b; }); break;
            case Same: two([](int a, int b) { return a == b; }); break;
            case Differs: two([](int a, int b) { return a != b; }); break;
            case And: two([](int a, int b) { return a && b; }); break;
            case Or: two([](int a, int b) { return a || b; }); break;
            case Least: two([](int a, int b) { return std::min(a, b); }); break;
            case Most: two([](int a, int b) { return std::max(a, b); }); break;
            case Not: stack[top - 1] = !stack[top - 1]; break;
            case Minus: stack[top - 1] = wrap(-static_cast<int64_t>(stack[top - 1])); break;
            case Size: stack[top - 1] = stack[top - 1] < 0 ? wrap(-static_cast<int64_t>(stack[top - 1])) : stack[top - 1]; break;
            case On: two([&](int a, int b) { return static_cast<int>(maps[op.value][(b & (MAP - 1)) * MAP + (a & (MAP - 1))]); }); break;
            case Pick: // Which one, and then what there is to pick from
            {
                top -= op.value;
                stack[top - 1] = stack[top + rest(stack[top - 1], op.value)];
                break;
            }
            }
        }
        return stack[0];
    }

    // Reads the text line by line, and writes every repeat and shape out as plain boxes
    class RecipeReader
    {
    public:
        RecipeReader(Recipe &recipe, std::string_view text, uint32_t seed) : r(recipe), m_seed(seed)
        {
            if (text.size() > Recipe::LONGEST)
                fail("This is too long. A recipe can have " + std::to_string(Recipe::LONGEST) + " characters.");
            size_t at = 0;
            while (at <= text.size())
            {
                const size_t end = std::min(text.find('\n', at), text.size());
                r.m_line = static_cast<int>(m_lines.size()) + 1;
                m_lines.push_back(split(text.substr(at, end - at)));
                at = end + 1;
            }
            // Which end belongs to which repeat or make
            m_ends.assign(m_lines.size(), 0);
            std::vector<size_t> open;
            for (size_t i = 0; i < m_lines.size(); ++i)
            {
                r.m_line = static_cast<int>(i) + 1;
                const std::string &verb = m_lines[i][0].text;
                if (verb == "repeat" || verb == "make")
                    open.push_back(i);
                if (verb == "end")
                {
                    if (open.empty())
                        fail("This end has nothing to end.");
                    m_ends[open.back()] = i;
                    open.pop_back();
                }
            }
            if (!open.empty())
            {
                r.m_line = static_cast<int>(open.back()) + 1;
                fail("This " + m_lines[open.back()][0].text + " needs an end.");
            }
            Recipe::Scope scope;
            scope.names["seed"] = static_cast<int32_t>(seed);
            const auto &materials = Recipe::materials();
            for (size_t i = 0; i < materials.size(); ++i)
                scope.names[materials[i]] = static_cast<int32_t>(i);
            block(0, m_lines.size(), scope, 0);
        }

    private:
        using Token = Recipe::Token;
        using Code = Recipe::Code;
        using Scope = Recipe::Scope;

        [[noreturn]] void fail(const std::string &why) { throw std::runtime_error(why); }

        std::vector<Token> split(std::string_view line)
        {
            std::vector<Token> out;
            for (size_t i = 0; i < line.size();)
            {
                const char c = line[i];
                if (c == '#')
                    break;
                if (c == ' ' || c == '\t' || c == '\r')
                {
                    ++i;
                    continue;
                }
                const size_t from = i;
                const auto letter = [](char k) { return (k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') || k == '_'; };
                const auto digit = [](char k) { return k >= '0' && k <= '9'; };
                if (digit(c))
                {
                    while (i < line.size() && digit(line[i]))
                        ++i;
                    if (i - from > 9)
                        fail("That number is too big.");
                    out.push_back({std::string(line.substr(from, i - from)), 'n'});
                }
                else if (letter(c))
                {
                    while (i < line.size() && (letter(line[i]) || digit(line[i])))
                        ++i;
                    std::string word(line.substr(from, i - from));
                    for (char &k : word)
                        k = k >= 'A' && k <= 'Z' ? static_cast<char>(k + 32) : k;
                    if (out.empty() && word == "name") // The rest of the line, as it is
                    {
                        std::string rest(line.substr(std::min(i + 1, line.size())));
                        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '\r'))
                            rest.pop_back();
                        size_t cut = std::min<size_t>(60, rest.size());
                        while (cut < rest.size() && (rest[cut] & 0xC0) == 0x80) // Never through a letter
                            --cut;
                        r.m_name = rest.substr(0, cut);
                        return {{"", 'e', false}};
                    }
                    out.push_back({word, 'w'});
                }
                else if (i + 1 < line.size() && line[i + 1] == '=' && (c == '<' || c == '>' || c == '=' || c == '!'))
                {
                    out.push_back({std::string(line.substr(i, 2)), 'o'});
                    i += 2;
                }
                else if (std::string_view("+-*/%<>()&|!,:=").find(c) != std::string_view::npos)
                {
                    const auto gap = [&](size_t k) { return line[k] == ' ' || line[k] == '\t'; };
                    out.push_back({std::string(1, c), 'o', c == '-' && i > 0 && gap(i - 1) && i + 1 < line.size() && !gap(i + 1)});
                    ++i;
                }
                else
                    fail(static_cast<unsigned char>(c) < 128 ? std::string("I don't know this sign: ") + c : std::string("Only plain letters, digits and signs, except in the name and after a #."));
            }
            out.push_back({"", 'e'});
            return out;
        }

        // --- expressions, into code for a little stack machine
        bool is(const char *text) const { return (*m_line)[m_at].text == text && (*m_line)[m_at].kind != 'e'; }
        bool eat(const char *text) { return is(text) && ++m_at; }
        void need(const char *text, const std::string &why) { if (!eat(text)) fail(why); }
        void put(Code &code, uint8_t op, int32_t value, int grows)
        {
            code.push_back({op, value});
            m_deep += grows;
            m_most = std::max(m_most, m_deep);
            if (m_most > 60 || code.size() > 600)
                fail("That is too much for one line.");
        }

        void either(Code &c)
        {
            struct Deeper
            {
                int &n;
                explicit Deeper(int &d) : n(d) { ++n; }
                ~Deeper() { --n; }
            } deeper{m_nested};
            if (m_nested > 40)
                fail("Too many brackets inside each other.");
            both(c);
            while (eat("|"))
                both(c), put(c, Or, 0, -1);
        }
        void both(Code &c)
        {
            compared(c);
            while (eat("&"))
                compared(c), put(c, And, 0, -1);
        }
        void compared(Code &c)
        {
            sum(c);
            static const std::vector<std::pair<const char *, uint8_t>> ops{{"<", Less}, {">", More}, {"<=", LessSame}, {">=", MoreSame}, {"==", Same}, {"!=", Differs}};
            for (const auto &[text, op] : ops)
                if (eat(text))
                {
                    sum(c);
                    put(c, op, 0, -1);
                    return;
                }
        }
        void sum(Code &c)
        {
            product(c);
            for (;;)
                if (eat("+"))
                    product(c), put(c, Add, 0, -1);
                else if (is("-") && !(m_spaced && (*m_line)[m_at].starts))
                    ++m_at, product(c), put(c, Subtract, 0, -1);
                else
                    return;
        }
        void product(Code &c)
        {
            one(c);
            for (;;)
                if (eat("*"))
                    one(c), put(c, Times, 0, -1);
                else if (eat("/"))
                    one(c), put(c, Divide, 0, -1);
                else if (eat("%"))
                    one(c), put(c, Rest, 0, -1);
                else
                    return;
        }
        void one(Code &c)
        {
            const Token &t = (*m_line)[m_at];
            if (t.kind == 'n')
            {
                ++m_at;
                return put(c, Number, std::stoi(t.text), 1);
            }
            if (eat("-"))
                return one(c), put(c, Minus, 0, 0);
            if (eat("!"))
                return one(c), put(c, Not, 0, 0);
            if (eat("("))
            {
                const bool spaced = m_spaced; // Inside brackets, a minus is always a minus
                m_spaced = false;
                either(c);
                m_spaced = spaced;
                return need(")", "A bracket is still open here.");
            }
            if (t.kind != 'w')
                fail(t.kind == 'e' ? "Something is missing at the end of this line." : "I didn't expect " + t.text + " here.");
            ++m_at;
            const std::string word = t.text;
            if (is("(")) // on(map, a, b), pick(which, a, b, ...), min, max, abs
            {
                ++m_at;
                int32_t map = 0;
                if (word == "on")
                {
                    const auto known = m_maps.find((*m_line)[m_at].text);
                    if (known == m_maps.end())
                        fail("Nothing called " + (*m_line)[m_at].text + " has been grown.");
                    map = known->second;
                    ++m_at;
                    need(",", "on needs a map and two numbers, like on(worn, x, z).");
                }
                int count = 0;
                const bool spaced = m_spaced;
                m_spaced = false;
                do
                    either(c), ++count;
                while (eat(","));
                m_spaced = spaced;
                need(")", "A bracket is still open here.");
                if (word == "on" && count == 2)
                    return put(c, On, map, -1);
                if ((word == "min" || word == "max") && count == 2)
                    return put(c, word == "min" ? Least : Most, 0, -1);
                if (word == "abs" && count == 1)
                    return put(c, Size, 0, 0);
                if (word == "pick" && count > 1)
                    return put(c, Pick, count - 1, 1 - count);
                fail(word == "on" || word == "min" || word == "max" || word == "abs" || word == "pick" ? word + " has the wrong number of things in it." : "I don't know how to work out " + word + "().");
            }
            if (m_voxel && (word == "x" || word == "y" || word == "z"))
                return put(c, static_cast<uint8_t>(word == "x" ? X : word == "y" ? Y : Z), 0, 1);
            const auto known = m_scope->names.find(word);
            if (known == m_scope->names.end())
                fail("I don't know what " + word + " is.");
            put(c, Number, known->second, 1);
        }
        Code code(bool voxel) // voxel: whether x, y and z mean the one being painted
        {
            Code c;
            m_deep = m_most = m_nested = 0;
            m_voxel = voxel;
            either(c);
            return c;
        }
        int number()
        {
            const Code c = code(false);
            work(c.size());
            return Recipe::run(c, 0, 0, 0, r.m_maps);
        }
        // A number for one voxel, or from:to, which doesn't include the last. Several stand side by
        // side on a line, so a minus with a space only before it starts the next one.
        void range(int &from, int &to)
        {
            from = std::clamp(number(), -100000, 100000);
            to = eat(":") ? std::clamp(number(), -100000, 100000) : from + 1;
        }

        void work(uint64_t much)
        {
            m_work += much;
            if (m_work > Recipe::MOST_WORK)
                fail("This asks for too much work. Paint smaller boxes, or repeat less.");
        }
        std::string word(const std::string &what)
        {
            const Token &t = (*m_line)[m_at];
            if (t.kind != 'w')
                fail("This needs " + what + ".");
            ++m_at;
            return t.text;
        }
        std::string newWord(const std::string &what)
        {
            const std::string w = word(what);
            const auto &materials = Recipe::materials();
            if (w == "x" || w == "y" || w == "z" || w == "if" || w == "seed" || std::find(materials.begin(), materials.end(), w) != materials.end() || std::find(VERBS.begin(), VERBS.end(), w) != VERBS.end())
                fail(w + " already means something. Choose another name.");
            return w;
        }

        void paint(std::array<int, 3> from, std::array<int, 3> to, const Scope &scope, bool carve, const Code &extra = {})
        {
            Recipe::Step step;
            step.origin = scope.origin;
            step.paint = carve ? Code{{Number, 0}} : code(true);
            if (eat("if"))
                step.when = code(true);
            if (!extra.empty())
            {
                const bool had = !step.when.empty();
                step.when.insert(step.when.end(), extra.begin(), extra.end());
                if (had)
                    step.when.push_back({And, 0});
            }
            uint64_t voxels = 1;
            for (int a = 0; a < 3; ++a)
            {
                step.from[a] = std::clamp(from[a] + scope.origin[a], 0, static_cast<int>(r.m_size));
                step.to[a] = std::clamp(to[a] + scope.origin[a], 0, static_cast<int>(r.m_size));
                voxels *= static_cast<uint64_t>(std::max(0, step.to[a] - step.from[a]));
            }
            work(voxels * (step.when.size() + (step.paint.size() > 1 ? step.paint.size() : 0) + 4) / 6);
            if (voxels == 0)
                return;
            if (r.m_steps.size() >= Recipe::MOST_STEPS)
                fail("This has too many steps.");
            r.m_steps.push_back(std::move(step));
        }
        static void push(Code &c, uint8_t op, int v = 0) { c.push_back({op, v}); }
        // (2x - a)^2, for round things. Twice the size, so that a middle can be between two voxels.
        static void square(Code &c, uint8_t axis, int middle)
        {
            for (int i = 0; i < 2; ++i)
                push(c, Number, 2), push(c, axis), push(c, Times), push(c, Number, middle), push(c, Subtract), i ? push(c, Times) : void();
        }

        void block(size_t from, size_t to, Scope &scope, int deep)
        {
            if (deep > 12)
                fail("Shapes inside shapes inside shapes: this goes too deep.");
            for (size_t i = from; i < to; ++i)
            {
                r.m_line = static_cast<int>(i) + 1;
                work(40);
                m_line = &m_lines[i];
                m_scope = &scope;
                m_at = 0;
                m_spaced = false;
                if ((*m_line)[0].kind == 'e')
                    continue;
                const std::string verb = word("a verb to start with");
                if (verb == "end")
                    continue;
                if (verb == "repeat")
                {
                    const std::string name = newWord("a name to count with, like repeat i 0:5");
                    int a, b;
                    range(a, b);
                    done();
                    const bool had = scope.names.count(name);
                    const int before = had ? scope.names[name] : 0;
                    for (int v = a; v < b; ++v)
                    {
                        scope.names[name] = v;
                        work(20);
                        block(i + 1, m_ends[i], scope, deep + 1);
                    }
                    if (had) scope.names[name] = before; else scope.names.erase(name);
                    i = m_ends[i];
                    continue;
                }
                if (verb == "make")
                {
                    Shape shape{i + 1, m_ends[i], {}};
                    const std::string name = newWord("a name for the shape");
                    while ((*m_line)[m_at].kind != 'e')
                        shape.names.push_back(newWord("a name for each number the shape needs"));
                    m_shapes[name] = shape;
                    i = m_ends[i];
                    continue;
                }
                if (verb == "put")
                {
                    const std::string name = word("the name of a shape, like put stool 60 0 21");
                    const auto known = m_shapes.find(name);
                    if (known == m_shapes.end())
                        fail("No shape called " + name + " has been made yet.");
                    const Shape shape = known->second;
                    work(400);
                    Scope inside = scope;
                    m_spaced = true;
                    for (int a = 0; a < 3; ++a)
                        inside.origin[a] = std::clamp(inside.origin[a] + number(), -100000, 100000);
                    for (const std::string &n : shape.names)
                        inside.names[n] = number();
                    done();
                    block(shape.from, shape.to, inside, deep + 1);
                    r.m_line = static_cast<int>(i) + 1;
                    continue;
                }
                simple(verb, scope);
                done();
            }
        }
        void done()
        {
            if ((*m_line)[m_at].kind != 'e')
                fail("I didn't expect " + (*m_line)[m_at].text + " here.");
        }

        void simple(const std::string &verb, Scope &scope)
        {
            m_spaced = true;
            const bool carve = verb == "carve";
            if (verb == "box" || carve)
            {
                std::array<int, 3> from, to;
                for (int a = 0; a < 3; ++a)
                    range(from[a], to[a]);
                m_spaced = false;
                paint(from, to, scope, carve);
            }
            else if (verb == "ball" || verb == "tube") // ball x y z size, tube x from:to z size
            {
                std::array<int, 3> from, to, at;
                int high = 0;
                range(at[0], high);
                range(from[1], to[1]);
                at[1] = from[1];
                range(at[2], high);
                const int wide = std::clamp(number(), 0, 1000);
                m_spaced = false;
                Code round;
                const int even = wide % 2 == 0; // Its middle is then between two voxels
                square(round, X, 2 * at[0] - even);
                square(round, Z, 2 * at[2] - even);
                push(round, Add);
                if (verb == "ball")
                {
                    square(round, Y, 2 * at[1] - even);
                    push(round, Add);
                    from[1] = at[1] - wide / 2, to[1] = at[1] + wide / 2 + 1;
                }
                push(round, Number, wide * wide);
                push(round, Less);
                for (int a : {0, 2})
                    from[a] = at[a] - wide / 2, to[a] = at[a] + wide / 2 + 1;
                paint(from, to, scope, false, round);
            }
            else if (verb == "world")
            {
                const int size = number();
                if (size != 16 && size != 32 && size != 64 && size != 128)
                    fail("A world is 16, 32, 64 or 128 voxels wide.");
                if (!r.m_steps.empty())
                    fail("Say how big the world is before painting in it.");
                r.m_size = static_cast<uint32_t>(size);
            }
            else if (verb == "let")
            {
                const std::string name = newWord("a name, like let wall 40");
                eat("=");
                m_spaced = false;
                scope.names[name] = number();
            }
            else if (verb == "origin")
            {
                for (int a = 0; a < 3; ++a)
                    scope.origin[a] = std::clamp(number(), -100000, 100000);
            }
            else if (verb == "grow" || verb == "rule")
            {
                const std::string name = newWord("a name for what grows");
                if (r.m_maps.size() >= 32)
                    fail("That is more than 32 things grown.");
                if (verb == "rule")
                    r.m_maps.push_back(stripes(std::clamp(number(), 0, 255)));
                else
                {
                    const int percent = std::clamp(number(), 0, 100);
                    const int salt = (*m_line)[m_at].kind == 'e' ? static_cast<int>(r.m_maps.size()) * 7919 : number();
                    const int steps = (*m_line)[m_at].kind == 'e' ? 4 : std::clamp(number(), 0, 40);
                    work(100000 * static_cast<uint64_t>(steps + 1));
                    r.m_maps.push_back(blots(m_seed + static_cast<uint32_t>(salt), percent, steps));
                }
                m_maps[name] = static_cast<int32_t>(r.m_maps.size()) - 1;
            }
            else if (verb == "person")
            {
                const std::string name = word("who it is, like person manager 40 64");
                const auto &looks = Recipe::looks();
                const auto look = std::find(looks.begin(), looks.end(), name);
                if (look == looks.end())
                    fail("I don't know anyone called " + name + ".");
                if (r.m_people.size() >= 8)
                    fail("Eight people are the most there can be.");
                Recipe::Person p;
                p.look = static_cast<int>(look - looks.begin());
                p.x = number() + scope.origin[0];
                p.z = number() + scope.origin[2];
                p.fromX = p.x - 24, p.toX = p.x + 24, p.fromZ = p.z - 24, p.toZ = p.z + 24;
                if ((*m_line)[m_at].kind != 'e') // Where they may go
                {
                    range(p.fromX, p.toX), range(p.fromZ, p.toZ);
                    p.fromX += scope.origin[0], p.toX += scope.origin[0], p.fromZ += scope.origin[2], p.toZ += scope.origin[2];
                }
                const int most = static_cast<int>(r.m_size) - 1;
                for (int *v : {&p.x, &p.z, &p.fromX, &p.toX, &p.fromZ, &p.toZ})
                    *v = std::clamp(*v, 0, most);
                r.m_people.push_back(p);
            }
            else if (verb == "stand" || verb == "walk") // stand x y z [degrees], walk x z [degrees]
            {
                r.m_view[0] = number() + scope.origin[0];
                r.m_view[1] = verb == "stand" ? number() + scope.origin[1] : 0;
                r.m_view[2] = number() + scope.origin[2];
                r.m_view[3] = (*m_line)[m_at].kind == 'e' ? 0 : rest(number(), 360);
                r.m_view[4] = verb == "walk";
            }
            else if (verb == "grill")
            {
                std::array<int, 3> at;
                for (int a = 0; a < 3; ++a)
                    at[a] = number() + scope.origin[a];
                r.m_grill = at;
            }
            else
                fail("I don't know how to " + verb + ".");
        }

        struct Shape
        {
            size_t from, to;
            std::vector<std::string> names;
        };
        Recipe &r;
        uint32_t m_seed;
        std::vector<std::vector<Token>> m_lines;
        std::vector<size_t> m_ends;
        std::map<std::string, int32_t> m_maps;
        std::map<std::string, Shape> m_shapes;
        const std::vector<Token> *m_line{nullptr};
        const Scope *m_scope{nullptr};
        size_t m_at{0};
        uint64_t m_work{0};
        int m_deep{0}, m_most{0}, m_nested{0};
        bool m_voxel{false}, m_spaced{false};
    };

    Recipe::Recipe(std::string_view text, uint32_t seed)
    {
        try
        {
            RecipeReader(*this, text, seed);
            if (m_steps.empty())
                m_line = 0, m_error = "There is nothing in this place yet. Try: box 0:128 0:4 0:128 cream";
        }
        catch (const std::exception &e)
        {
            m_error = e.what();
            m_steps.clear();
            m_people.clear();
        }
        if (m_error.empty())
            m_line = 0;
        const int wide = static_cast<int>(m_size);
        if (m_view[0] < 0) // Nobody said where: in the middle of the near side
            m_view = {wide / 16 + 2, 0, wide / 2, 0, 1};
        m_voxels.assign(static_cast<size_t>(m_size) * m_size * m_size, 0);
    }

    void Recipe::grow(size_t step)
    {
        for (; m_done < std::min(step, m_steps.size()); ++m_done)
        {
            const Step &s = m_steps[m_done];
            const bool plain = s.paint.size() == 1 && s.paint[0].code == Number;
            const int most = static_cast<int>(materials().size());
            for (int z = s.from[2]; z < s.to[2]; ++z)
                for (int y = s.from[1]; y < s.to[1]; ++y)
                    for (int x = s.from[0]; x < s.to[0]; ++x)
                    {
                        const int u = x - s.origin[0], v = y - s.origin[1], w = z - s.origin[2];
                        if (!s.when.empty() && !run(s.when, u, v, w, m_maps))
                            continue;
                        const int m = plain ? s.paint[0].value : run(s.paint, u, v, w, m_maps);
                        m_voxels[(z * m_size + y) * m_size + x] = static_cast<uint8_t>(m >= 0 && m < most ? m : 0);
                    }
        }
    }

    VoxDag Recipe::tree() const
    {
        uint32_t levels = 0;
        while (uint32_t{1} << levels < m_size)
            ++levels;
        VoxDag tree{levels};
        tree.build([this](uint32_t x, uint32_t y, uint32_t z) { return get(x, y, z); });
        return tree;
    }

    int Recipe::floor(int x, int z) const
    {
        const int n = static_cast<int>(m_size);
        if (x < 0 || z < 0 || x >= n || z >= n)
            return -1;
        for (int y = 0; y < n; ++y)
        {
            if (!get(x, y, z) || (y + 1 < n && get(x, y + 1, z)))
                continue; // Not a surface
            int room = 1;
            while (room <= 30 && y + room < n && !get(x, y + room, z))
                ++room;
            if (room > 30 || y + room >= n)
                return y + 1;
        }
        return -1;
    }
}
