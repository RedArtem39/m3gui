var fails = 0, total = 0;
function eq(a, b, msg) { total++; var sa = JSON.stringify(a), sb = JSON.stringify(b); if (sa !== sb) { fails++; console.log("FAIL " + (msg||"") + ": got " + sa + " expected " + sb); } }
eq(1+2, 3, "add");
eq("a" + 1, "a1");
eq([1,2,3].map(x => x * 2), [2,4,6]);
eq([3,1,2].sort(), [1,2,3]);
eq([10,9,1].sort(), [1,10,9]);
eq([10,9,1].sort((a,b)=>a-b), [1,9,10]);
let {a, b: [c, d = 5], ...rest} = {a: 1, b: [2], x: 7, y: 8};
eq([a,c,d,rest], [1,2,5,{x:7,y:8}]);
const f = (x, y = 2, ...z) => x + y + z.length;
eq(f(1), 3); eq(f(1,1,1,1), 4);
class A { constructor(x) { this.x = x; } get dbl() { return this.x*2; } static make() { return new A(4); } hi() { return "A" + this.x; } }
class B extends A { constructor() { super(10); this.y = 1; } hi() { return "B" + super.hi(); } }
eq(new B().hi(), "BA10"); eq(A.make().dbl, 8); eq(new B() instanceof A, true);
eq(`t ${1+1} ${"x"}`, "t 2 x");
eq(typeof undefinedvar, "undefined");
eq([..."héllo"].length, 5);
eq("abc".toUpperCase(), "ABC"); eq("Привіт".toUpperCase(), "ПРИВІТ"); eq("ПРИВІТ".toLowerCase(), "привіт");
eq("a-b-c".split("-"), ["a","b","c"]);
eq("a1b22c".replace(/\d+/g, m => "<"+m+">"), "a<1>b<22>c");
eq(/(\d+)-(\d+)/.exec("x 12-34 y").slice(1), ["12","34"]);
eq("2020-01-02".match(/(?<y>\d{4})-(?<m>\d\d)/).groups.y, "2020");
eq("aBc".replace(/b/i, "[$&]"), "a[B]c");
eq(JSON.stringify({a:[1,{b:2}],c:"x"}), '{"a":[1,{"b":2}],"c":"x"}');
eq(JSON.parse('{"a":[1,2,{"b":null}]}'), {a:[1,2,{b:null}]});
eq(JSON.stringify({a:1,b:[1,2]}, null, 2), '{\n  "a": 1,\n  "b": [\n    1,\n    2\n  ]\n}');
eq(0.1+0.2, 0.30000000000000004); eq(String(1e21), "1e+21"); eq(String(1/3), "0.3333333333333333"); eq(String(-1e-7), "-1e-7");
eq((1234.5678).toFixed(2), "1234.57"); eq((2.5).toFixed(0), "3"); eq((0.000001234).toString(), "0.000001234");
eq(parseInt("ff", 16), 255); eq(parseFloat("3.14abc"), 3.14); eq(Number("  12  "), 12); eq(Number("x"), null);
eq([1,[2,[3,[4]]]].flat(Infinity), [1,2,3,4]);
var m = new Map([[1,"a"],[2,"b"]]); m.set(3,"c"); eq([...m.keys()], [1,2,3]); eq(m.size, 3);
var s = new Set([1,2,2,3]); eq(s.size, 3); eq([...s], [1,2,3]);
eq(Object.entries({a:1,b:2}), [["a",1],["b",2]]);
eq(Object.keys("ab"), ["0","1"]);
var out = []; for (var i = 0; i < 3; i++) { out.push(() => i); } eq(out.map(f => f()), [3,3,3]);
out = []; for (let i = 0; i < 3; i++) { out.push(() => i); } eq(out.map(f => f()), [0,1,2]);
var o = {a:1, get b() { return this.a + 1; }, ["c"+1]: 3, m() { return this.a; }}; eq([o.b, o.c1, o.m()], [2,3,1]);
label: for (var i = 0; i < 3; i++) { for (var j = 0; j < 3; j++) { if (j == 1) continue label; if (i == 2) break label; } }
eq([i, j], [2, 0]);
try { null.x } catch (e) { eq(e instanceof TypeError, true); eq(e.message, "Cannot read properties of null (reading 'x')"); }
try { undefinedFn() } catch (e) { eq(e.name, "ReferenceError"); }
function fin() { try { return 1 } finally { out = "fin" } } eq(fin(), 1); eq(out, "fin");
eq(((a, b) => a ?? b)(null, 5), 5); eq(o?.zz?.yy, undefined); eq(o?.m?.(), 1);
eq([1,2,3].includes(2), true); eq("abc".at(-1), "c"); eq(2 ** 10, 1024); eq(7 % -3, 1);
eq(new Date(2020, 0, 15, 10, 30).getMonth(), 0); eq(new Date("2020-03-04T05:06:07Z").toISOString(), "2020-03-04T05:06:07.000Z");
eq(Math.max(1, 5, 3), 5); eq(Math.round(2.5), 3); eq(Math.round(-2.5), -2);
eq([1,2,3].reduce((a, b) => a + b, 0), 6);
eq(Array.from({length: 3}, (_, i) => i * i), [0,1,4]);
eq(Array.from("abc"), ["a","b","c"]);
var it = { [Symbol.iterator]() { var i = 0; return { next: () => i < 3 ? {value: i++, done: false} : {done: true} }; } };
eq([...it], [0,1,2]);
switch (3) { case 1: cnt = 1; break; case 3: cnt = 3; case 4: cnt += 4; break; default: cnt = 99; } eq(cnt, 7);
eq(typeof null, "object"); eq(void 0, undefined); eq(1 < 2 < 3, true); eq("b" > "a", true); eq(null == undefined, true); eq(null === undefined, false);
eq([1,2,3].indexOf(4), -1); eq("x".padStart(3, "ab"), "abx"); eq("abc".repeat(2), "abcabc");
eq(encodeURIComponent("a b&ж"), "a%20b%26%D0%B6"); eq(decodeURIComponent("%D0%B6"), "ж");
eq(Number.MAX_SAFE_INTEGER, 9007199254740991); eq((255).toString(16), "ff"); eq((0.5).toString(2), "0.1");
eq(isNaN("abc"), true); eq([,1].length, 2);
eq(new Error("boom").message, "boom"); class MyErr extends Error { constructor(m) { super(m); this.name = "MyErr"; } } 
try { throw new MyErr("x") } catch (e) { eq([e instanceof MyErr, e instanceof Error, e.name, e.message], [true, true, "MyErr", "x"]); }
eq(Object.getOwnPropertyNames(class { static a() {} }).includes("a"), true);
var big = 0; for (var i = 0; i < 300000; i++) big += i % 7; eq(big, 899997);
function fib(n) { return n < 2 ? n : fib(n-1) + fib(n-2); } eq(fib(22), 17711);
eq("a,b".split(/,/), ["a","b"]); eq("abc".split(""), ["a","b","c"]); eq("a1b2".split(/(\d)/), ["a","1","b","2",""]);
eq("The Quick".replace(/(?<first>\w+) (?<second>\w+)/, "$<second> $<first>"), "Quick The");
eq([..."a1b2".matchAll(/\d/g)].map(m => m[0] + m.index), ["11","23"]);
eq(/^[\w.]+@[a-z]+\.[a-z]{2,}$/i.test("Foo.Bar@Example.com"), true);
eq(/a(?=b)/.test("ab"), true); eq(/a(?!b)/.test("ab"), false); eq(/(?<=\$)\d+/.exec("cost $42")[0], "42");
eq("aaa".lastIndexOf("a"), 2);
console.log(fails ? ("FAILED " + fails + "/" + total) : ("all " + total + " passed"));
