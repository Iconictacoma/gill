#include "lexer.hpp"
#include "parser.hpp"
#include <cstdlib>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <regex>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
namespace fs=std::filesystem;

static std::string compilerExecutable(){
 if(const char* configured=std::getenv("CXX");configured&&*configured)return configured;
#ifdef _MSC_VER
 return "cl";
#else
 return "c++";
#endif
}

static bool isMsvcDriver(const std::string& executable){
 std::string name=fs::path(executable).filename().string();
 for(char& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
 return name=="cl"||name=="cl.exe"||name=="clang-cl"||name=="clang-cl.exe";
}

static int runProcess(const std::string& executable,const std::vector<std::string>& arguments){
#ifdef _WIN32
 std::vector<std::string> storage;
 storage.reserve(arguments.size()+1);
 storage.push_back(executable);
 storage.insert(storage.end(),arguments.begin(),arguments.end());
 std::vector<const char*> argv;
 argv.reserve(storage.size()+1);
 for(const auto& arg:storage)argv.push_back(arg.c_str());
 argv.push_back(nullptr);
 intptr_t result=_spawnvp(_P_WAIT,executable.c_str(),argv.data());
 return result==-1?errno:static_cast<int>(result);
#else
 pid_t child=fork();
 if(child<0)return errno;
 if(child==0){
   std::vector<char*> argv;
   argv.reserve(arguments.size()+2);
   argv.push_back(const_cast<char*>(executable.c_str()));
   for(const auto& arg:arguments)argv.push_back(const_cast<char*>(arg.c_str()));
   argv.push_back(nullptr);
   execvp(executable.c_str(),argv.data());
   _exit(errno==0?127:errno);
 }
 int status=0;
 while(waitpid(child,&status,0)<0){if(errno==EINTR)continue;return errno;}
 if(WIFEXITED(status))return WEXITSTATUS(status);
 if(WIFSIGNALED(status))return 128+WTERMSIG(status);
 return 1;
#endif
}
static std::string cppType(const std::string&t){
 static const std::unordered_map<std::string,std::string> m={{"i8","std::int8_t"},{"i16","std::int16_t"},{"i32","std::int32_t"},{"int","std::int32_t"},{"i64","std::int64_t"},{"i128","__int128"},{"u8","std::uint8_t"},{"u16","std::uint16_t"},{"u32","std::uint32_t"},{"u64","std::uint64_t"},{"u128","unsigned __int128"},{"isize","std::intptr_t"},{"usize","std::uintptr_t"},{"f32","float"},{"f64","double"},{"bool","bool"},{"char","char"},{"string","std::string"},{"string[]","std::vector<std::string>"},{"zString*","char**"},{"nil","void"}};
 auto i=m.find(t);if(i!=m.end())return i->second;
 if(t.size()>2&&t.substr(t.size()-2)=="[]")return "std::vector<"+cppType(t.substr(0,t.size()-2))+">";
 if(t.size()>1&&t.back()=='*')return cppType(t.substr(0,t.size()-1))+"*";
 return "auto";
}
static std::string lowerCasts(const std::string& input);
static void emitStmt(std::ostream&o,const g2m::Statement&s,int d){
 std::string pad(d,' ');using K=g2m::Statement::Kind;
 switch(s.kind){
 case K::Variable:o<<pad<<(s.constant?"const ":"")<<cppType(s.declaredType)<<" "<<s.name<<" = "<<lowerCasts(s.value)<<";\n";break;
 case K::Expression:o<<pad<<lowerCasts(s.value)<<";\n";break;
 case K::Return:o<<pad<<"return"<<(s.value.empty()?"":" "+lowerCasts(s.value))<<";\n";break;
 case K::Break:o<<pad<<"break;\n";break;
 case K::Continue:o<<pad<<"continue;\n";break;
 case K::Block:o<<pad<<"{\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;
 case K::If:o<<pad<<"if ("<<lowerCasts(s.condition)<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}";if(!s.otherwise.empty()){o<<" else {\n";for(auto&x:s.otherwise)emitStmt(o,x,d+2);o<<pad<<"}";}o<<"\n";break;
 case K::While:o<<pad<<"while ("<<lowerCasts(s.condition)<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;
 case K::For:{std::string init=s.name;static const std::unordered_map<std::string,std::string> aliases={{"i8","std::int8_t"},{"i16","std::int16_t"},{"i32","std::int32_t"},{"int","std::int32_t"},{"i64","std::int64_t"},{"u8","std::uint8_t"},{"u16","std::uint16_t"},{"u32","std::uint32_t"},{"u64","std::uint64_t"},{"f32","float"},{"f64","double"},{"bool","bool"},{"char","char"},{"string","std::string"}};for(auto&[a,b]:aliases){if(init.rfind(a+" ",0)==0){init.replace(0,a.size(),b);break;}}o<<pad<<"for ("<<lowerCasts(init)<<"; "<<lowerCasts(s.condition)<<"; "<<lowerCasts(s.increment)<<") {\n";for(auto&x:s.body)emitStmt(o,x,d+2);o<<pad<<"}\n";break;}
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
static bool isNumericType(const std::string& t){return isIntegerType(t)||isFloatType(t);}
static bool isPointerType(const std::string& t){return t.size()>1&&t.back()=='*';}
static bool isArrayType(const std::string& t){return t.size()>2&&t.substr(t.size()-2)=="[]";}
static bool knownType(const std::string& t){
 static const std::unordered_set<std::string> types={"nil","i8","i16","i32","int","i64","i128","u8","u16","u32","u64","u128","isize","usize","f32","f64","bool","char","string","zString*"};
 if(types.count(t))return true;
 if(isPointerType(t))return knownType(t.substr(0,t.size()-1)) || t=="zString*";
 if(isArrayType(t))return knownType(t.substr(0,t.size()-2));
 return false;
}
static std::string trimCopy(std::string s){
 auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos)return {};
 auto b=s.find_last_not_of(" \t\r\n");return s.substr(a,b-a+1);
}
static std::vector<std::string> splitTopLevel(const std::string& s,char delimiter=','){
 std::vector<std::string> out;std::size_t begin=0;int par=0,br=0,sq=0;char quote=0;bool escape=false;
 for(std::size_t i=0;i<s.size();++i){char c=s[i];
   if(quote){if(escape)escape=false;else if(c=='\\')escape=true;else if(c==quote)quote=0;continue;}
   if(c=='"'||c=='\''){quote=c;continue;}
   if(c=='(')++par;else if(c==')')--par;else if(c=='{')++br;else if(c=='}')--br;else if(c=='[')++sq;else if(c==']')--sq;
   else if(c==delimiter&&par==0&&br==0&&sq==0){out.push_back(trimCopy(s.substr(begin,i-begin)));begin=i+1;}
 }
 auto tail=trimCopy(s.substr(begin));if(!tail.empty()||!out.empty())out.push_back(tail);return out;
}
static bool numericLiteral(const std::string& e){return std::regex_match(trimCopy(e),std::regex(R"([0-9]+)"));}
static bool floatLiteral(const std::string& e){return std::regex_match(trimCopy(e),std::regex(R"([0-9]+\.[0-9]+)"));}
static bool assignableType(const std::string& from,const std::string& to){
 if(from.empty()||to.empty())return true;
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
static bool explicitCastAllowed(const std::string& from,const std::string& to){
 if(from==to)return true;
 if(isNumericType(from)&&isNumericType(to))return true;
 if(isPointerType(from)&&isPointerType(to))return true;
 return false;
}
static std::string matchingCallName(const std::string& e,std::string& inside){
 auto open=e.find('(');if(open==std::string::npos||e.empty()||e.back()!=')')return {};
 int depth=0;char quote=0;bool esc=false;std::size_t close=std::string::npos;
 for(std::size_t i=open;i<e.size();++i){char c=e[i];if(quote){if(esc)esc=false;else if(c=='\\')esc=true;else if(c==quote)quote=0;continue;}if(c=='"'||c=='\''){quote=c;continue;}if(c=='(')++depth;else if(c==')'&&--depth==0){close=i;break;}}
 if(close!=e.size()-1)return {};
 auto name=trimCopy(e.substr(0,open));if(!std::regex_match(name,std::regex(R"([A-Za-z_][A-Za-z0-9_:]*)")))return {};
 inside=e.substr(open+1,close-open-1);return name;
}
struct TypeContext {
 const std::unordered_map<std::string,std::string>& vars;
 const std::unordered_map<std::string,const g2m::Function*>& funcs;
 const std::string& module;
 std::string* error=nullptr;
};
static std::string inferType(const std::string& raw,const TypeContext& ctx);
static bool validateCalls(const std::string& expression,const TypeContext& ctx);
static std::string inferType(const std::string& raw,const TypeContext& ctx){
 std::string e=trimCopy(raw);if(e.empty())return "nil";
 while(e.size()>1&&e.front()=='('&&e.back()==')')e=trimCopy(e.substr(1,e.size()-2));
 if(e=="true"||e=="false")return "bool";
 if(e=="nil")return "nil";
 if(e.size()>=2&&e.front()=='"'&&e.back()=='"')return "string";
 if(e.size()>=2&&e.front()=='\''&&e.back()=='\'')return "char";
 if(numericLiteral(e))return "i32";
 if(floatLiteral(e))return "f64";
 // Explicit Gill cast: cast<T>(expression).
 {
   std::smatch cm;
   if(std::regex_match(e,cm,std::regex(R"(cast\s*<\s*([A-Za-z_][A-Za-z0-9_ \t*]*)\s*>\s*\((.*)\))"))){
     std::string target=cm[1].str(),inner=cm[2].str();
     target=std::regex_replace(target,std::regex(R"(\s+)"),"");
     if(!knownType(target)){if(ctx.error)*ctx.error="cast uses unknown target type '"+target+"'";return {};}
     auto from=inferType(inner,ctx);
     if(!from.empty()&&!explicitCastAllowed(from,target)){if(ctx.error)*ctx.error="cannot explicitly cast '"+from+"' to '"+target+"'";return {};}
     if(!from.empty()&&!validateCalls(inner,ctx))return {};
     return target;
   }
 }
 // Address-of and dereference.
 if(e[0]=='&'){
   auto operand=trimCopy(e.substr(1));auto v=ctx.vars.find(operand);
   if(v==ctx.vars.end()){if(ctx.error)*ctx.error="address-of requires a known variable, got '"+operand+"'";return {};}
   return v->second+"*";
 }
 if(e[0]=='*'){
   auto operand=inferType(e.substr(1),ctx);
   if(!isPointerType(operand)){if(ctx.error)*ctx.error="cannot dereference non-pointer expression of type '"+operand+"'";return {};}
   return operand.substr(0,operand.size()-1);
 }
 // Array/pointer indexing.
 auto lb=e.find('[');
 if(lb!=std::string::npos&&e.back()==']'){
   auto base=trimCopy(e.substr(0,lb));auto bt=inferType(base,ctx);
   if(!isArrayType(bt)&&!isPointerType(bt)){if(ctx.error)*ctx.error="indexing requires an array or pointer, got '"+bt+"'";return {};}
   auto index=inferType(e.substr(lb+1,e.size()-lb-2),ctx);
   if(!index.empty()&&!isIntegerType(index)){if(ctx.error)*ctx.error="array index must be an integer, got '"+index+"'";return {};}
   return bt.substr(0,bt.size()-(isArrayType(bt)?2:1));
 }
 auto v=ctx.vars.find(e);if(v!=ctx.vars.end())return v->second;
 // Built-in standard-library calls currently supplied by the generated runtime.
 if(e.rfind("str::contains",0)==0||e.rfind("str::starts_with",0)==0||e.rfind("str::ends_with",0)==0)return "bool";
 if(e.rfind("io::read_line",0)==0)return "string";
 if(e.rfind("io::read_char",0)==0)return "char";
 if(e.rfind("io::eof",0)==0)return "bool";
 if(e.rfind("env::",0)==0)return "bool";
 // Direct call, including qualified calls.
 std::string inside;auto name=matchingCallName(e,inside);
 if(!name.empty()){
   auto f=ctx.funcs.end();
   if(name.find("::")==std::string::npos){
     if(!ctx.module.empty())f=ctx.funcs.find(ctx.module+"::"+name);
     if(f==ctx.funcs.end())f=ctx.funcs.find(name);
   }else f=ctx.funcs.find(name);
   if(f!=ctx.funcs.end()){
     if(!validateCalls(e,ctx))return {};
     return f->second->returnType;
   }
 }
 // Boolean expressions.
 if(e.find("==")!=std::string::npos||e.find("!=")!=std::string::npos||e.find("<=")!=std::string::npos||e.find(">=")!=std::string::npos||
    e.find("&&")!=std::string::npos||e.find("||")!=std::string::npos)return "bool";
 if(e.find('<')!=std::string::npos||e.find('>')!=std::string::npos)return "bool";
 // Infer arithmetic from known operands.
 bool hasFloat=false,hasInteger=false,hasString=false,hasBool=false;
 std::regex atom(R"([A-Za-z_][A-Za-z0-9_:]*|[0-9]+(?:\.[0-9]+)?|"[^"]*"|'[^']*')");
 for(std::sregex_iterator it(e.begin(),e.end(),atom),end;it!=end;++it){
   std::string a=it->str();if(a.front()=='"'){hasString=true;continue;}if(a.front()=='\'')continue;
   if(std::isdigit((unsigned char)a.front())){if(a.find('.')!=std::string::npos)hasFloat=true;else hasInteger=true;continue;}
   if(a=="true"||a=="false"){hasBool=true;continue;}
   auto q=ctx.vars.find(a);if(q!=ctx.vars.end()){if(isFloatType(q->second))hasFloat=true;else if(isIntegerType(q->second))hasInteger=true;else if(q->second=="string")hasString=true;else if(q->second=="bool")hasBool=true;}
 }
 if(hasString)return "string";
 if(hasBool&&!hasFloat&&!hasInteger)return "bool";
 if(hasFloat)return "f64";
 if(hasInteger)return "i32";
 return {};
}
static bool validateCalls(const std::string& expression,const TypeContext& ctx){
 // Scan nested calls while ignoring string/character literals.
 const std::string& s=expression;
 for(std::size_t i=0;i<s.size();){
   if(s[i]=='"'||s[i]=='\''){char q=s[i++];bool esc=false;while(i<s.size()){char c=s[i++];if(esc)esc=false;else if(c=='\\')esc=true;else if(c==q)break;}continue;}
   if(std::isalpha((unsigned char)s[i])||s[i]=='_'){
     std::size_t b=i++;while(i<s.size()&&(std::isalnum((unsigned char)s[i])||s[i]=='_'||(s[i]==':'&&i+1<s.size()&&s[i+1]==':'))){if(s[i]==':')i+=2;else ++i;}
     std::string name=s.substr(b,i-b);std::size_t j=i;while(j<s.size()&&std::isspace((unsigned char)s[j]))++j;
     if(j<s.size()&&s[j]=='('){
       int depth=1;std::size_t k=j+1;char q=0;bool esc=false;
       for(;k<s.size()&&depth;++k){char c=s[k];if(q){if(esc)esc=false;else if(c=='\\')esc=true;else if(c==q)q=0;continue;}if(c=='"'||c=='\''){q=c;continue;}if(c=='(')++depth;else if(c==')')--depth;}
       if(depth==0){
         std::string argsText=s.substr(j+1,k-j-2);
         if(name.rfind("cast",0)==0&&name=="cast"){}
         else{
           auto f=ctx.funcs.end();
           if(name.find("::")==std::string::npos){
             if(!ctx.module.empty())f=ctx.funcs.find(ctx.module+"::"+name);
             if(f==ctx.funcs.end())f=ctx.funcs.find(name);
           }else f=ctx.funcs.find(name);
           if(f!=ctx.funcs.end()){
             const auto& params=f->second->parameters;auto args=splitTopLevel(argsText);
             if(argsText.empty())args.clear();
             bool variadic=!params.empty()&&params.back().variadic;
             std::size_t required=params.size()-(variadic?1:0);
             if(args.size()<required||(!variadic&&args.size()!=params.size())){
               if(ctx.error)*ctx.error="function '"+name+"' expects "+std::to_string(variadic?required:params.size())+(variadic?" or more":"")+" argument(s), got "+std::to_string(args.size());
               return false;
             }
             for(std::size_t n=0;n<args.size()&&n<params.size();++n){
               if(variadic&&n>=required)break;
               auto actual=inferType(args[n],ctx);if(!ctx.error->empty())return false;auto expected=params[n].type;
               bool literalFit=(isIntegerType(expected)&&numericLiteral(args[n]))||(isFloatType(expected)&&floatLiteral(args[n]));
               if(!actual.empty()&&!assignableType(actual,expected)&&!literalFit){
                 if(ctx.error)*ctx.error="argument "+std::to_string(n+1)+" of '"+name+"' expects '"+expected+"', got '"+actual+"'";
                 return false;
               }
             }
           }
         }
         if(!validateCalls(argsText,ctx))return false;
         i=k;continue;
       }
     }
     continue;
   }
   ++i;
 }
 return true;
}
static std::size_t findAssignmentOperator(const std::string& s){
 int par=0,br=0,sq=0;char quote=0;bool esc=false;
 for(std::size_t i=0;i<s.size();++i){char c=s[i];
   if(quote){if(esc)esc=false;else if(c=='\\')esc=true;else if(c==quote)quote=0;continue;}
   if(c=='"'||c=='\''){quote=c;continue;}
   if(c=='(')++par;else if(c==')')--par;else if(c=='{')++br;else if(c=='}')--br;else if(c=='[')++sq;else if(c==']')--sq;
   else if(c=='='&&par==0&&br==0&&sq==0&&(i==0||(s[i-1]!='='&&s[i-1]!='!'&&s[i-1]!='<'&&s[i-1]!='>'))&&(i+1==s.size()||s[i+1]!='='))return i;
 }
 return std::string::npos;
}
static bool checkStatements(const std::vector<g2m::Statement>& statements,std::unordered_map<std::string,std::string>& vars,
 const std::string& returnType,const std::unordered_map<std::string,const g2m::Function*>& funcs,const std::string& module,std::string& err){
 using K=g2m::Statement::Kind;
 for(const auto& s:statements){
   TypeContext ctx{vars,funcs,module,&err};
   if(s.kind==K::Variable){
     if(!knownType(s.declaredType)){err="unknown type '"+s.declaredType+"'";return false;}
     std::string actual;
     if(isArrayType(s.declaredType)&&s.value.size()>=2&&s.value.front()=='{'&&s.value.back()=='}'){
       auto elements=splitTopLevel(s.value.substr(1,s.value.size()-2));
       for(const auto& item:elements){auto et=inferType(item,ctx);if(!err.empty())return false;auto target=s.declaredType.substr(0,s.declaredType.size()-2);
         if(!et.empty()&&!assignableType(et,target)&&!((isIntegerType(target)&&numericLiteral(item))||(isFloatType(target)&&floatLiteral(item)))){err="array element expects '"+target+"', got '"+et+"'";return false;}
         if(!validateCalls(item,ctx))return false;
       }
       actual=s.declaredType;
     }else actual=inferType(s.value,ctx);
     if(!err.empty())return false;
     if(!validateCalls(s.value,ctx))return false;
     bool literalFit=(isIntegerType(s.declaredType)&&numericLiteral(s.value))||(isFloatType(s.declaredType)&&floatLiteral(s.value));
     if(!assignableType(actual,s.declaredType)&&!literalFit){err="cannot initialize variable '"+s.name+"' of type '"+s.declaredType+"' with value of type '"+actual+"'";return false;}
     vars[s.name]=s.declaredType;
   }else if(s.kind==K::Return){
     auto actual=s.value.empty()?"nil":inferType(s.value,ctx);
     if(!err.empty())return false;
     if(!validateCalls(s.value,ctx))return false;
     bool literalFit=(isIntegerType(returnType)&&numericLiteral(s.value))||(isFloatType(returnType)&&floatLiteral(s.value));
     if(!assignableType(actual,returnType)&&!literalFit){err="return type mismatch: function returns '"+returnType+"' but expression has type '"+actual+"'";return false;}
   }else if(s.kind==K::Expression){
     if(!validateCalls(s.value,ctx))return false;
     // Validate simple assignment targets, including pointer and array element assignments.
     auto eq=findAssignmentOperator(s.value);if(eq!=std::string::npos){
       std::string lhs=trimCopy(s.value.substr(0,eq)),rhs=trimCopy(s.value.substr(eq+1));
       auto lt=inferType(lhs,ctx),rt=inferType(rhs,ctx);
       if(!err.empty())return false;
       if(!lt.empty()&&!rt.empty()&&!assignableType(rt,lt)){err="cannot assign expression '"+rhs+"' of type '"+rt+"' to '"+lhs+"' of type '"+lt+"'";return false;}
     }
   }else if(s.kind==K::If||s.kind==K::While){
     auto cond=inferType(s.condition,ctx);
     if(!err.empty())return false;
     if(!cond.empty()&&cond!="bool"){err="condition must have type 'bool', got '"+cond+"'";return false;}
     if(!validateCalls(s.condition,ctx))return false;
     auto nested=vars;if(!checkStatements(s.body,nested,returnType,funcs,module,err))return false;
     nested=vars;if(!checkStatements(s.otherwise,nested,returnType,funcs,module,err))return false;
   }else if(s.kind==K::Block){
     auto nested=vars;if(!checkStatements(s.body,nested,returnType,funcs,module,err))return false;
   }else if(s.kind==K::For){
     if(!validateCalls(s.name,ctx)||!validateCalls(s.condition,ctx)||!validateCalls(s.increment,ctx))return false;
     auto nested=vars;if(!checkStatements(s.body,nested,returnType,funcs,module,err))return false;
   }
 }
 return true;
}
static bool validateTypes(const std::vector<g2m::Function>& functions,std::string& err){
 std::unordered_map<std::string,const g2m::Function*> funcs;
 for(const auto& f:functions){
   funcs[f.name]=&f;
   funcs[f.moduleName.empty()?f.name:f.moduleName+"::"+f.name]=&f;
 }
 for(const auto& f:functions){
   if(!knownType(f.returnType)){err="function '"+f.name+"' has unknown return type '"+f.returnType+"'";return false;}
   std::unordered_map<std::string,std::string> vars;
   for(const auto& p:f.parameters){
     if(!knownType(p.type)){err="parameter '"+p.name+"' has unknown type '"+p.type+"'";return false;}
     vars[p.name]=p.type;
   }
   if(!f.declarationOnly&&!checkStatements(f.body,vars,f.returnType,funcs,f.moduleName,err)){
     err="in function '"+(f.moduleName.empty()?f.name:f.moduleName+"::"+f.name)+"': "+err;return false;
   }
 }
 return true;
}
static std::string lowerCasts(const std::string& input){
 std::string out;
 for(std::size_t i=0;i<input.size();){
   if(input.compare(i,4,"cast")==0&&(i==0||!(std::isalnum((unsigned char)input[i-1])||input[i-1]=='_'))){
     std::size_t p=i+4;while(p<input.size()&&std::isspace((unsigned char)input[p]))++p;
     if(p<input.size()&&input[p]=='<'){
       auto gt=input.find('>',p+1);
       if(gt!=std::string::npos){
         std::string type=trimCopy(input.substr(p+1,gt-p-1));
         type=std::regex_replace(type,std::regex(R"(\s+)"),"");
         std::size_t op=gt+1;
         while(op<input.size()&&std::isspace((unsigned char)input[op]))++op;
         if(op<input.size()&&input[op]=='('){
           int depth=1;std::size_t j=op+1;char q=0;bool esc=false;
           for(;j<input.size()&&depth;++j){char c=input[j];if(q){if(esc)esc=false;else if(c=='\\')esc=true;else if(c==q)q=0;continue;}if(c=='"'||c=='\''){q=c;continue;}if(c=='(')++depth;else if(c==')')--depth;}
           if(depth==0){std::string inner=input.substr(op+1,j-op-2);
             const bool pointerTarget=!type.empty()&&type.back()=='*';
             out+=(pointerTarget?"reinterpret_cast<":"static_cast<")+cppType(type)+">("+lowerCasts(inner)+")";i=j;continue;}
         }
       }
     }
   }
   out+=input[i++];
 }
 return out;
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
   if(f[i]=='\\'&&i+1<f.size()){char e=f[i+1];out<<(e=='n'?'\n':e=='t'?'\t':e);i+=2;continue;}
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
 if(c=='x')tmp<<std::hex;
 if(c=='o')tmp<<std::oct;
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
 if(!cpp.parent_path().empty()){
   std::error_code directoryError;
   fs::create_directories(cpp.parent_path(),directoryError);
   if(directoryError){std::cerr<<"g2m: cannot create output directory: "<<directoryError.message()<<"\n";return 1;}
 }
 if(!emit(allFunctions,rootProgram.moduleName,cpp,err)){std::cerr<<"g2m: "<<err<<"\n";return 1;}
 const std::string cxx=compilerExecutable();
 const bool msvc=isMsvcDriver(cxx);
#ifdef _WIN32
 if(fs::path(output).extension().empty())output+=".exe";
#endif
 std::vector<std::string> compilerArgs;
 if(msvc){
   compilerArgs={"/nologo","/std:c++20","/EHsc","/W4"};
   if(release){compilerArgs.push_back("/O2");compilerArgs.push_back("/DNDEBUG");}
   else{compilerArgs.push_back("/Od");compilerArgs.push_back("/Zi");}
   compilerArgs.push_back(cpp.string());
   compilerArgs.push_back("/Fe:"+output);
   compilerArgs.push_back("/Fo:"+(output+".obj"));
 }else{
   compilerArgs={cpp.string(),"-std=c++20","-Wall","-Wextra"};
   if(release){compilerArgs.push_back("-O2");compilerArgs.push_back("-DNDEBUG");}
   else{compilerArgs.push_back("-O0");compilerArgs.push_back("-g");}
   compilerArgs.push_back("-o");compilerArgs.push_back(output);
 }
 int rc=runProcess(cxx,compilerArgs);
 std::error_code ec;
 fs::remove(cpp,ec);
 if(msvc)fs::remove(output+".obj",ec);
 if(rc){std::cerr<<"g2m: host C++ compiler '"<<cxx<<"' failed (exit code "<<rc<<")\n";return 1;}
 std::cout<<"g2m: created executable '"<<output<<"'\n";return 0;
}
