#include "lexer.hpp"
#include "parser.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
namespace fs=std::filesystem;
static std::string shquote(const std::string&s){std::string o="'";for(char c:s){if(c=='\'')o+="'\\''";else o+=c;}return o+"'";}
static std::string cppType(const std::string&t){static const std::unordered_map<std::string,std::string> m={{"i8","std::int8_t"},{"i16","std::int16_t"},{"i32","std::int32_t"},{"int","std::int32_t"},{"i64","std::int64_t"},{"i128","__int128"},{"u8","std::uint8_t"},{"u16","std::uint16_t"},{"u32","std::uint32_t"},{"u64","std::uint64_t"},{"u128","unsigned __int128"},{"isize","std::intptr_t"},{"usize","std::uintptr_t"},{"f32","float"},{"f64","double"},{"bool","bool"},{"char","char"},{"string","std::string"},{"string[]","std::vector<std::string>"},{"zString*","char**"},{"nil","void"}};auto i=m.find(t);return i==m.end()?"auto":i->second;}
static void emitStmt(std::ostream&o,const g2m::Statement&s,int d){
 std::string pad(d,' ');using K=g2m::Statement::Kind;
 switch(s.kind){
 case K::Variable:o<<pad<<(s.constant?"const ":"")<<cppType(s.declaredType)<<" "<<s.name<<" = "<<s.value<<";\n";break;
 case K::Expression:o<<pad<<s.value<<";\n";break;
 case K::Return:o<<pad<<"return"<<(s.value.empty()?"":" "+s.value)<<";\n";break;
 case K::Break:o<<pad<<"break;\n";break;
 case K::Continue:o<<pad<<"continue;\n";break;
 case K::Block:o<<pad<<"{\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;
 case K::If:o<<pad<<"if ("<<s.condition<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}";if(!s.otherwise.empty()){o<<" else {\n";for(auto&x:s.otherwise)emitStmt(o,x,d+2);o<<pad<<"}";}o<<"\n";break;
 case K::While:o<<pad<<"while ("<<s.condition<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;
 case K::For:{std::string init=s.name;static const std::unordered_map<std::string,std::string> aliases={{"i8","std::int8_t"},{"i16","std::int16_t"},{"i32","std::int32_t"},{"int","std::int32_t"},{"i64","std::int64_t"},{"u8","std::uint8_t"},{"u16","std::uint16_t"},{"u32","std::uint32_t"},{"u64","std::uint64_t"},{"f32","float"},{"f64","double"},{"bool","bool"},{"char","char"},{"string","std::string"}};for(auto&[a,b]:aliases){if(init.rfind(a+" ",0)==0){init.replace(0,a.size(),b);break;}}o<<pad<<"for ("<<init<<"; "<<s.condition<<"; "<<s.increment<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;}
 }
}
static void openModule(std::ostream& o,const std::string& module){
 if(!module.empty()) o<<"namespace "<<module<<" {\n";
}
static void closeModule(std::ostream& o,const std::string& module){
 if(!module.empty()) o<<"} // namespace "<<module<<"\n";
}
static void collectExpressions(const std::vector<g2m::Statement>& statements,std::vector<std::string>& out){
 for(const auto& s:statements){
   if(!s.value.empty())out.push_back(s.value);
   if(!s.condition.empty())out.push_back(s.condition);
   if(!s.increment.empty())out.push_back(s.increment);
   if(!s.name.empty()&&s.kind==g2m::Statement::Kind::For)out.push_back(s.name);
   collectExpressions(s.body,out);collectExpressions(s.otherwise,out);
 }
}
static bool validateVisibility(const std::vector<g2m::Function>& functions,std::string& err){
 std::unordered_map<std::string,const g2m::Function*> byQualified;
 std::unordered_map<std::string,std::vector<const g2m::Function*>> byName;
 for(const auto& f:functions){
   std::string q=f.moduleName.empty()?f.name:f.moduleName+"::"+f.name;
   byQualified.emplace(q,&f);byName[f.name].push_back(&f);
 }
 const std::regex qualifiedCall(R"(((?:[A-Za-z_][A-Za-z0-9_]*::)+)([A-Za-z_][A-Za-z0-9_]*)\s*\()");
 const std::regex plainCall(R"(\b([A-Za-z_][A-Za-z0-9_]*)\s*\()");
 for(const auto& caller:functions){
   std::vector<std::string> expressions;collectExpressions(caller.body,expressions);
   for(const auto& expression:expressions){
     std::string code=expression;
     // Ignore call-like text inside string and character literals.
     for(std::size_t i=0;i<code.size();){
       if(code[i]=='"'||code[i]=='\''){
         char quote=code[i];code[i++]=' ';
         while(i<code.size()){
           if(code[i]=='\\'){code[i++]=' ';if(i<code.size())code[i++]=' ';continue;}
           char c=code[i];code[i++]=' ';if(c==quote)break;
         }
       }else ++i;
     }
     for(std::sregex_iterator it(code.begin(),code.end(),qualifiedCall),end;it!=end;++it){
       std::string modulePath=(*it)[1].str();modulePath.resize(modulePath.size()-2);
       std::string functionName=(*it)[2].str();
       auto target=byQualified.find(modulePath+"::"+functionName);
       if(target!=byQualified.end() && target->second->moduleName!=caller.moduleName && !target->second->isPublic){
         err="function '"+modulePath+"::"+functionName+"' is private; declare it with 'pub fn' to call it from module '"+(caller.moduleName.empty()?"<root>":caller.moduleName)+"'";
         return false;
       }
     }
     for(std::sregex_iterator it(code.begin(),code.end(),plainCall),end;it!=end;++it){
       std::string name=(*it)[1].str();
       auto pos=static_cast<std::size_t>((*it).position());
       if(pos>=2 && code.substr(pos-2,2)=="::")continue;
       if(name=="if"||name=="while"||name=="for"||name=="switch")continue;
       auto found=byName.find(name);if(found==byName.end())continue;
       bool local=false;for(auto* candidate:found->second)if(candidate->moduleName==caller.moduleName)local=true;
       if(local)continue;
       err="function '"+name+"' belongs to another module; cross-module calls must use its qualified module path";
       return false;
     }
   }
 }
 return true;
}

static bool isIntegerType(const std::string& t){
 return t=="i8"||t=="i16"||t=="i32"||t=="int"||t=="i64"||t=="i128"||t=="isize"||
 t=="u8"||t=="u16"||t=="u32"||t=="u64"||t=="u128"||t=="usize";
}
static bool isFloatType(const std::string& t){return t=="f32"||t=="f64";}
static bool knownType(const std::string& t){
 static const std::unordered_set<std::string> types={"nil","i8","i16","i32","int","i64","i128","u8","u16","u32","u64","u128","isize","usize","f32","f64","bool","char","string","string[]","zString*"};
 if(types.count(t))return true;
 if(t.find('*')!=std::string::npos)return true;
 return false;
}
static std::string trimCopy(std::string s){
 auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos)return {};
 auto b=s.find_last_not_of(" \t\r\n");return s.substr(a,b-a+1);
}
static std::string inferSimpleType(const std::string& raw,const std::unordered_map<std::string,std::string>& vars,
 const std::unordered_map<std::string,std::string>& funcs){
 std::string e=trimCopy(raw);if(e.empty())return "nil";
 if(e=="true"||e=="false")return "bool";
 if(e.find("==")!=std::string::npos||e.find("!=")!=std::string::npos||e.find("<=")!=std::string::npos||e.find(">=")!=std::string::npos||e.find("<")!=std::string::npos||e.find(">")!=std::string::npos||e.find("&&")!=std::string::npos||e.find("||")!=std::string::npos)return "bool";
 if(e.rfind("str::contains",0)==0||e.rfind("str::starts_with",0)==0||e.rfind("str::ends_with",0)==0||e.rfind("env::",0)==0)return "bool";
 if(e.size()>=2&&e.front()=='"'&&e.back()=='"')return "string";
 if(e.size()>=2&&e.front()=='\''&&e.back()=='\'')return "char";
 if(std::regex_match(e,std::regex(R"([0-9]+)")))return "i32";
 if(std::regex_match(e,std::regex(R"([0-9]+\.[0-9]+)")))return "f64";
 // Strip fully enclosing parentheses.
 while(e.size()>1&&e.front()=='('&&e.back()==')')e=e.substr(1,e.size()-2);
 auto v=vars.find(e);if(v!=vars.end())return v->second;
 auto f=funcs.find(e);if(f!=funcs.end())return f->second;
 // A direct function call, including a qualified call.
 std::smatch m;
 if(std::regex_match(e,m,std::regex(R"(([A-Za-z_][A-Za-z0-9_:]*)\s*\(.*\))"))){
   auto it=funcs.find(m[1].str());if(it!=funcs.end())return it->second;
 }
 // Infer simple arithmetic expressions from identifiers and numeric literals.
 bool hasFloat=false,hasInteger=false,hasString=false,hasBool=false;
 std::regex atom(R"([A-Za-z_][A-Za-z0-9_:]*|[0-9]+(?:\.[0-9]+)?|"[^"]*"|'[^']*')");
 for(std::sregex_iterator it(e.begin(),e.end(),atom),end;it!=end;++it){
   std::string a=it->str();
   if(a.front()=='"'){hasString=true;continue;}
   if(a.front()=='\'')continue;
   if(std::isdigit((unsigned char)a.front())){if(a.find('.')!=std::string::npos)hasFloat=true;else hasInteger=true;continue;}
   if(a=="true"||a=="false"){hasBool=true;continue;}
   auto q=vars.find(a);if(q!=vars.end()){if(isFloatType(q->second))hasFloat=true;else if(isIntegerType(q->second))hasInteger=true;else if(q->second=="string")hasString=true;else if(q->second=="bool")hasBool=true;}
   auto fn=funcs.find(a);if(fn!=funcs.end()){if(isFloatType(fn->second))hasFloat=true;else if(isIntegerType(fn->second))hasInteger=true;else if(fn->second=="string")hasString=true;}
 }
 if(hasString)return "string";
 if(hasBool&&!hasFloat&&!hasInteger)return "bool";
 if(hasFloat)return "f64";
 if(hasInteger)return "i32";
 // Comparisons and logical expressions have bool result.
 if(e.find("==")!=std::string::npos||e.find("!=")!=std::string::npos||
    e.find("<")!=std::string::npos||e.find(">")!=std::string::npos||
    e.find("&&")!=std::string::npos||e.find("||")!=std::string::npos)return "bool";
 return {};
}
static bool assignableType(const std::string& from,const std::string& to){
 if(from.empty()||to.empty())return true; // Defer expressions outside this milestone.
 if(from==to)return true;
 if(isIntegerType(from)&&isIntegerType(to)){
   auto bits=[](const std::string& t){if(t=="isize"||t=="usize")return (int)(sizeof(void*)*8);if(t=="int")return 32;return std::stoi(t.substr(1));};
   bool fs=from[0]=='i'||from=="int"||from=="isize",ts=to[0]=='i'||to=="int"||to=="isize";
   return bits(to)>bits(from)||(bits(to)==bits(from)&&fs==ts);
 }
 if(isFloatType(from)&&isFloatType(to))return from=="f32"&&to=="f64";
 if(isIntegerType(from)&&isFloatType(to))return true;
 return false;
}
static bool checkStatements(const std::vector<g2m::Statement>& statements,std::unordered_map<std::string,std::string>& vars,
 const std::string& returnType,const std::unordered_map<std::string,std::string>& funcs,std::string& err){
 using K=g2m::Statement::Kind;
 for(const auto& s:statements){
   if(s.kind==K::Variable){
     if(!knownType(s.declaredType)){err="unknown type '"+s.declaredType+"'";return false;}
     auto actual=inferSimpleType(s.value,vars,funcs);
     if(!assignableType(actual,s.declaredType) && !(isIntegerType(actual)&&isIntegerType(s.declaredType)&&std::regex_match(trimCopy(s.value),std::regex(R"([0-9]+)"))) && !(isFloatType(actual)&&isFloatType(s.declaredType)&&std::regex_match(trimCopy(s.value),std::regex(R"([0-9]+\.[0-9]+)")))){err="cannot initialize '"+s.declaredType+"' with value of type '"+actual+"'";return false;}
     vars[s.name]=s.declaredType;
   }else if(s.kind==K::Return){
     auto actual=s.value.empty()?"nil":inferSimpleType(s.value,vars,funcs);
     if(!assignableType(actual,returnType)){err="return type mismatch: function returns '"+returnType+"' but expression has type '"+actual+"'";return false;}
   }else if(s.kind==K::If||s.kind==K::While){
     auto cond=inferSimpleType(s.condition,vars,funcs);
     if(!cond.empty()&&cond!="bool"){err="condition must have type 'bool', got '"+cond+"'";return false;}
     auto nested=vars;if(!checkStatements(s.body,nested,returnType,funcs,err))return false;
     nested=vars;if(!checkStatements(s.otherwise,nested,returnType,funcs,err))return false;
   }else if(s.kind==K::Block){
     auto nested=vars;if(!checkStatements(s.body,nested,returnType,funcs,err))return false;
   }
 }
 return true;
}
static bool validateTypes(const std::vector<g2m::Function>& functions,std::string& err){
 std::unordered_map<std::string,std::string> funcs;
 for(const auto& f:functions){
   funcs[f.name]=f.returnType;
   funcs[f.moduleName.empty()?f.name:f.moduleName+"::"+f.name]=f.returnType;
 }
 for(const auto& f:functions){
   if(!knownType(f.returnType)){err="function '"+f.name+"' has unknown return type '"+f.returnType+"'";return false;}
   std::unordered_map<std::string,std::string> vars;
   for(const auto& p:f.parameters){
     if(!knownType(p.type)){err="parameter '"+p.name+"' has unknown type '"+p.type+"'";return false;}
     vars[p.name]=p.type;
   }
   if(!f.declarationOnly&&!checkStatements(f.body,vars,f.returnType,funcs,err)){
     err="in function '"+(f.moduleName.empty()?f.name:f.moduleName+"::"+f.name)+"': "+err;return false;
   }
 }
 return true;
}

static bool emit(const std::vector<g2m::Function>& functions,const std::string& entryModule,const fs::path&path,std::string&err){
 const g2m::Function*main=nullptr;std::unordered_set<std::string>names;
 for(auto&f:functions){
   std::string qualified=f.moduleName.empty()?f.name:f.moduleName+"::"+f.name;
   if(!names.insert(qualified).second){err="duplicate function '"+qualified+"'";return false;}
   if(f.name=="main"&&f.moduleName==entryModule&&!f.declarationOnly)main=&f;
 }
 if(!main){err="missing fn main entry point";return false;}
 if(!(main->returnType=="nil"||main->returnType=="i32"||main->returnType=="int")){err="main must return nil, i32, or int";return false;}
 bool withArgs=false; if(!main->parameters.empty()){
 if(main->parameters.size()!=2 || main->parameters[0].type!="i32" ||
   (main->parameters[1].type!="string[]" && main->parameters[1].type!="zString*")){
   err="main parameters must be (), (i32 argc, string[] argv), or (i32 argc, zString* argv)";return false;
 } withArgs=true;
 }
 std::ofstream o(path);if(!o){err="cannot write temporary C++ source";return false;}
 o<<"#include <cstdint>\n#include <iostream>\n#include <string>\n#include <cmath>\n#include <cstdlib>\n#include <vector>\n#include <algorithm>\n#include <limits>\n#include <sstream>\n";
 o<<R"CPP(
#include <iomanip>
#include <type_traits>
#include <stdexcept>
#include <cctype>
#define printf gill_printf
template<class T> constexpr bool fmt_ok(char c) {
 using V=std::decay_t<T>;
 if(c=='d') return std::is_integral_v<V> && std::is_signed_v<V>;
 if(c=='u'||c=='x'||c=='o') return std::is_integral_v<V> && std::is_unsigned_v<V>;
 if(c=='f') return std::is_floating_point_v<V>;
 if(c=='c') return std::is_same_v<V,char>;
 if(c=='s') return std::is_same_v<V,std::string> || std::is_convertible_v<T,std::string>;
 if(c=='b') return std::is_same_v<V,bool>;
 return false;
}
inline void emit_fmt(std::ostream& out,const std::string& f,std::size_t& i) {
 while(i<f.size()){if(f[i]=='%'&&i+1<f.size()&&f[i+1]=='%'){out<<'%';i+=2;}else if(f[i]=='%')throw std::runtime_error("too few format arguments");else out<<f[i++];}
}
template<class T,class... R> void emit_fmt(std::ostream& out,const std::string& f,std::size_t& i,const T& value,const R&... rest) {
 while(i<f.size()){
   if(f[i]=='%'&&i+1<f.size()&&f[i+1]=='%'){out<<'%';i+=2;continue;}
   if(f[i]=='%')break;
   if(f[i]=='\\'&&i+1<f.size()){char e=f[i+1];out<<(e=='n'?'\\n':e=='t'?'\\t':e);i+=2;continue;}
   out<<f[i++];
 }
 if(i>=f.size())throw std::runtime_error("too many format arguments");
 ++i;
 int width=0,precision=-1;bool left=false,zero=false;
 if(i<f.size()&&f[i]=='-'){left=true;++i;}if(i<f.size()&&f[i]=='0'){zero=true;++i;}
 while(i<f.size()&&std::isdigit((unsigned char)f[i]))width=width*10+(f[i++]-'0');
 if(i<f.size()&&f[i]=='.'){++i;precision=0;while(i<f.size()&&std::isdigit((unsigned char)f[i]))precision=precision*10+(f[i++]-'0');}
 if(i>=f.size())throw std::runtime_error("incomplete format identifier");
 char c=f[i++];if(!fmt_ok<T>(c))throw std::runtime_error(std::string("format type mismatch for %")+c);
 std::ostringstream tmp;if(precision>=0)tmp<<std::fixed<<std::setprecision(precision);
 if(c=='x')tmp<<std::hex;if(c=='o')tmp<<std::oct;
 if constexpr(std::is_same_v<std::decay_t<T>,bool>)tmp<<(value?"true":"false");else tmp<<value;
 std::string v=tmp.str();if(width>(int)v.size()){std::string pad(width-v.size(),zero?'0':' ');v=left?v+pad:pad+v;}out<<v;
 emit_fmt(out,f,i,rest...);
}
template<class... T> void printf(const std::string& f,const T&... x){std::size_t i=0;emit_fmt(std::cout,f,i,x...);}
template<class... T> void printfn(const std::string& f,const T&... x){printf(f,x...);std::cout<<'\n';}
template<class T> void printn(const T& x){std::cout<<x<<'\n';}
template<class T> void print(const T& x){std::cout<<x;}
namespace io {
 inline std::string read_line(){ std::string value; std::getline(std::cin,value); return value; }
 inline char read_char(){ char value='\0'; if(!std::cin.get(value)) return '\0'; return value; }
 inline bool eof(){ return std::cin.eof(); }
 inline void write(const std::string& value){ std::cout<<value; }
 inline void writeln(const std::string& value){ std::cout<<value<<'\n'; }
}
namespace str {
 inline std::size_t length(const std::string& value){ return value.size(); }
 inline bool contains(const std::string& value,const std::string& sequence){ return value.find(sequence)!=std::string::npos; }
 inline bool starts_with(const std::string& value,const std::string& prefix){ return value.rfind(prefix,0)==0; }
 inline bool ends_with(const std::string& value,const std::string& suffix){ return value.size()>=suffix.size() && value.compare(value.size()-suffix.size(),suffix.size(),suffix)==0; }
 inline long long find(const std::string& value,const std::string& sequence){ auto p=value.find(sequence); return p==std::string::npos?-1:static_cast<long long>(p); }
 inline int parse_i32(const std::string& value){ return std::stoi(value); }
 inline double parse_f64(const std::string& value){ return std::stod(value); }
}
namespace env {
#if defined(_WIN32)
 inline constexpr bool WIN32=true;
#else
 inline constexpr bool WIN32=false;
#endif
#if defined(__linux__)
 inline constexpr bool LINUX=true;
#else
 inline constexpr bool LINUX=false;
#endif
#if defined(__APPLE__) && defined(__MACH__)
 inline constexpr bool MACOS=true;
#else
 inline constexpr bool MACOS=false;
#endif
#if defined(__FreeBSD__)
 inline constexpr bool FREEBSD=true;
#else
 inline constexpr bool FREEBSD=false;
#endif
#if defined(__ANDROID__)
 inline constexpr bool ANDROID=true;
#else
 inline constexpr bool ANDROID=false;
#endif
#if defined(__wasm__)
 inline constexpr bool WASM=true;
#else
 inline constexpr bool WASM=false;
#endif
#if defined(__x86_64__) || defined(_M_X64)
 inline constexpr bool X86_64=true;
#else
 inline constexpr bool X86_64=false;
#endif
#if defined(__i386__) || defined(_M_IX86)
 inline constexpr bool X86=true;
#else
 inline constexpr bool X86=false;
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
 inline constexpr bool AARCH64=true;
#else
 inline constexpr bool AARCH64=false;
#endif
#if defined(__arm__) || defined(_M_ARM)
 inline constexpr bool ARM=true;
#else
 inline constexpr bool ARM=false;
#endif
#if defined(__riscv) && __riscv_xlen==64
 inline constexpr bool RISCV64=true;
#else
 inline constexpr bool RISCV64=false;
#endif
#if defined(__riscv) && __riscv_xlen==32
 inline constexpr bool RISCV32=true;
#else
 inline constexpr bool RISCV32=false;
#endif
#ifdef NDEBUG
 inline constexpr bool RELEASE=true;
 inline constexpr bool DEBUG=false;
#else
 inline constexpr bool RELEASE=false;
 inline constexpr bool DEBUG=true;
#endif
}

)CPP";
 o<<"namespace gill { template<class T> auto length(const T& x){return x.size();} inline int parse_i32(const std::string&s){return std::stoi(s);} inline double parse_f64(const std::string&s){return std::stod(s);} template<class T> auto absolute(T x){return std::abs(x);} inline double sqrt(double x){return std::sqrt(x);} inline double pow(double a,double b){return std::pow(a,b);} }\n";
 for(auto&f:functions)if(!f.declarationOnly&&!(f.name=="main"&&f.moduleName.empty())){
   openModule(o,f.moduleName);
   o<<cppType(f.returnType)<<" "<<f.name<<"(";
   for(std::size_t i=0;i<f.parameters.size();++i){if(i)o<<",";o<<cppType(f.parameters[i].type)<<" "<<f.parameters[i].name;}
   o<<");\n";
   closeModule(o,f.moduleName);
 }
 for(auto&f:functions)if(!f.declarationOnly&&!(f.name=="main"&&f.moduleName.empty())){
   openModule(o,f.moduleName);
   o<<cppType(f.returnType)<<" "<<f.name<<"(";
   for(std::size_t i=0;i<f.parameters.size();++i){if(i)o<<",";o<<cppType(f.parameters[i].type)<<" "<<f.parameters[i].name;}
   o<<"){\n";
   for(auto&stmt:f.body)emitStmt(o,stmt,2);
   if(f.returnType=="nil")o<<"  return;\n";
   o<<"}\n";
   closeModule(o,f.moduleName);
 }
 if(!entryModule.empty()){
   if(withArgs && main->parameters[1].type=="string[]"){
     o<<"int main(int g2m_argc,char** g2m_argv){ std::vector<std::string> gill_argv; for(int i=0;i<g2m_argc;++i) gill_argv.emplace_back(g2m_argv[i]); ";
     if(main->returnType=="nil")o<<entryModule<<"::main(g2m_argc,gill_argv); return 0; }\n";
     else o<<"return "<<entryModule<<"::main(g2m_argc,gill_argv); }\n";
   } else if(withArgs){
     o<<"int main(int g2m_argc,char** g2m_argv){ ";
     if(main->returnType=="nil")o<<entryModule<<"::main(g2m_argc,g2m_argv); return 0; }\n";
     else o<<"return "<<entryModule<<"::main(g2m_argc,g2m_argv); }\n";
   } else {
     o<<"int main(){ ";
     if(main->returnType=="nil")o<<entryModule<<"::main(); return 0; }\n";
     else o<<"return "<<entryModule<<"::main(); }\n";
   }
 } else {
   if(withArgs && main->parameters[1].type=="string[]") o<<"int main(int g2m_argc,char** g2m_argv){ std::vector<std::string> gill_argv; for(int i=0;i<g2m_argc;++i) gill_argv.emplace_back(g2m_argv[i]);\n";
   else if(withArgs) o<<"int main(int g2m_argc,char** g2m_argv){\n";
   else o<<"int main(){\n";
   if(withArgs){
     o<<"  "<<cppType(main->parameters[0].type)<<" "<<main->parameters[0].name<<" = g2m_argc;\n";
     if(main->parameters[1].type=="string[]")o<<"  auto "<<main->parameters[1].name<<" = gill_argv;\n";
     else o<<"  char** "<<main->parameters[1].name<<" = g2m_argv;\n";
   }
   for(auto&stmt:main->body)emitStmt(o,stmt,2);
   o<<"  return 0;\n}\n";
 }
 return true;
}
static bool isBuiltinModule(const std::string& name){
 return name=="stdlib" || name.rfind("stdlib::",0)==0;
}
static fs::path moduleFilePath(const fs::path& root,const std::string& module){
 fs::path rel;
 std::size_t start=0;
 while(start<module.size()){
   auto end=module.find("::",start);
   rel/=module.substr(start,end==std::string::npos?std::string::npos:end-start);
   if(end==std::string::npos)break;
   start=end+2;
 }
 rel += ".gill";
 return root/rel;
}
static bool parseSource(const fs::path& path,g2m::Program& program,std::string& err){
 std::ifstream in(path);
 if(!in){err="cannot open source file '"+path.string()+"'";return false;}
 std::string src((std::istreambuf_iterator<char>(in)),{});
 g2m::Lexer lex(src);auto tokens=lex.scan();
 if(!lex.errors().empty()){for(auto&e:lex.errors())err+=path.string()+": "+e+"\n";return false;}
 g2m::Parser parser(tokens);program=parser.parse();
 if(!parser.errors().empty()){for(auto&e:parser.errors())err+=path.string()+": "+e+"\n";return false;}
 return true;
}
struct ModuleLoader {
 std::vector<fs::path> searchRoots;
 std::unordered_map<std::string,fs::path> loaded;
 std::unordered_set<std::string> visiting;
 std::vector<g2m::Function> functions;
 std::string error;
 bool load(const std::string& module,const fs::path& importer){
   if(isBuiltinModule(module))return true;
   if(loaded.find(module)!=loaded.end())return true;
   if(visiting.count(module)){
     error="circular module import detected for '"+module+"'";
     return false;
   }
   visiting.insert(module);
   std::vector<fs::path> roots;
   if(!importer.empty())roots.push_back(importer.parent_path());
   for(const auto&r:searchRoots)roots.push_back(r);
   fs::path found;
   for(const auto&r:roots){
     std::error_code ec;
     auto candidate=moduleFilePath(r,module);
     if(fs::is_regular_file(candidate,ec)){
       found=fs::weakly_canonical(candidate,ec);
       if(ec)found=fs::absolute(candidate);
       break;
     }
   }
   if(found.empty()){
     visiting.erase(module);
     error="cannot resolve module '"+module+"' imported by '"+importer.string()+"' (expected a matching .gill file; use -I to add search directories)";
     return false;
   }
   g2m::Program program;
   if(!parseSource(found,program,error)){visiting.erase(module);return false;}
   if(program.moduleName!=module){
     visiting.erase(module);
     error="module file '"+found.string()+"' must declare 'module "+module+";' (or 'pub module "+module+";')";
     return false;
   }
   loaded.emplace(module,found);
   for(const auto& dependency:program.imports){
     if(!load(dependency,found)){visiting.erase(module);return false;}
   }
   for(auto&f:program.functions){f.moduleName=program.moduleName;functions.push_back(std::move(f));}
   visiting.erase(module);
   return true;
 }
};
int main(int argc,char**argv){
 if(argc<2){std::cerr<<"Usage: g2m <file.gill> [-c output] [-Ro] [-I directory]...\n";return 1;}
 std::string input=argv[1],output;bool release=false;std::vector<fs::path> includeDirs;
 for(int i=2;i<argc;++i){
   std::string a=argv[i];
   if(a=="-c"){if(++i>=argc){std::cerr<<"g2m: -c requires output name\n";return 1;}output=argv[i];}
   else if(a=="-I"){if(++i>=argc){std::cerr<<"g2m: -I requires a directory\n";return 1;}includeDirs.emplace_back(argv[i]);}
   else if(a.rfind("-I",0)==0&&a.size()>2)includeDirs.emplace_back(a.substr(2));
   else if(a=="-Ro")release=true;
   else{std::cerr<<"g2m: unknown option "<<a<<"\n";return 1;}
 }
 fs::path inputPath=fs::absolute(input);
 if(output.empty())output=fs::path(input).stem().string();
 g2m::Program rootProgram;std::string err;
 if(!parseSource(inputPath,rootProgram,err)){std::cerr<<"g2m: "<<err;return 1;}
 ModuleLoader loader;
 loader.searchRoots=includeDirs;
 loader.searchRoots.push_back(inputPath.parent_path());
 loader.searchRoots.push_back(fs::current_path());
 if(!rootProgram.moduleName.empty())loader.loaded.emplace(rootProgram.moduleName,inputPath);
 for(const auto&module:rootProgram.imports){
   if(!loader.load(module,inputPath)){std::cerr<<"g2m: "<<loader.error<<"\n";return 1;}
 }
 std::vector<g2m::Function> allFunctions=std::move(loader.functions);
 for(auto&f:rootProgram.functions){f.moduleName=rootProgram.moduleName;allFunctions.push_back(std::move(f));}
 if(!validateVisibility(allFunctions,err)){std::cerr<<"g2m: "<<err<<"\n";return 1;}
 if(!validateTypes(allFunctions,err)){std::cerr<<"g2m: type error: "<<err<<"\n";return 1;}
 fs::path cpp=output+".g2m.cpp";
 if(!emit(allFunctions,rootProgram.moduleName,cpp,err)){std::cerr<<"g2m: "<<err<<"\n";return 1;}
 const char*cxx=std::getenv("CXX");
 std::string cmd=shquote(cxx?cxx:"c++")+" "+shquote(cpp.string())+
   (release?" -std=c++20 -O2 -DNDEBUG":" -std=c++20 -O0 -g")+" -o "+shquote(output);
 int rc=std::system(cmd.c_str());std::error_code ec;fs::remove(cpp,ec);
 if(rc){std::cerr<<"g2m: host C++ compiler failed\n";return 1;}
 std::cout<<"g2m: created executable '"<<output<<"'\n";return 0;
}
