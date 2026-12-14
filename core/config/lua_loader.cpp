#include "config/lua_loader.h"

#include <lua.hpp>

#include <cmath>
#include <cstdlib>
#include <map>

namespace phone::config {

namespace {

constexpr int kHookStep = 1000;

struct MemoryBudget {
  std::size_t used{0};
  std::size_t limit{0};
};

struct InstructionBudget {
  long remaining{0};
};

struct Job {
  std::string_view source;
  std::string_view name;
  const LuaLimits* limits{nullptr};
  std::size_t entries{0};
  Value result;
  std::string error;
};

void* limitedAlloc(void* ud, void* ptr, std::size_t osize, std::size_t nsize) {
  auto* b = static_cast<MemoryBudget*>(ud);
  const std::size_t old = ptr ? osize : 0;  // osize is a type tag when ptr is null
  if (nsize == 0) {
    if (ptr) b->used -= old;
    std::free(ptr);
    return nullptr;
  }
  if (nsize > old && b->used - old + nsize > b->limit) return nullptr;
  void* p = std::realloc(ptr, nsize);
  if (p) b->used = b->used - old + nsize;
  return p;
}

void countHook(lua_State* L, lua_Debug*) {
  auto* budget = *static_cast<InstructionBudget**>(lua_getextraspace(L));
  budget->remaining -= kHookStep;
  if (budget->remaining <= 0) luaL_error(L, "instruction limit exceeded");
}

// No C++ objects with destructors may be alive in functions that can raise a
// Lua error (longjmp), so these helpers hold only plain data.
void removeGlobal(lua_State* L, const char* name) {
  lua_pushnil(L);
  lua_setglobal(L, name);
}

void openSafeLibraries(lua_State* L) {
  luaL_requiref(L, "_G", luaopen_base, 1);
  lua_pop(L, 1);
  luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
  lua_pop(L, 1);
  luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
  lua_pop(L, 1);
  luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
  lua_pop(L, 1);
  luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
  lua_pop(L, 1);

  for (const char* name : {"dofile", "loadfile", "load", "print", "collectgarbage"}) removeGlobal(L, name);

  lua_getglobal(L, LUA_STRLIBNAME);
  for (const char* name : {"find", "match", "gmatch", "gsub"}) {
    lua_pushnil(L);
    lua_setfield(L, -2, name);
  }
  lua_pop(L, 1);
}

// Plain-data conversion. The Lua calls used here (type, next, raw access to
// existing values, tolstring on strings) do not allocate or raise errors.
bool convert(lua_State* L, int idx, int depth, const std::string& path, Job& job, Value& out) {
  idx = lua_absindex(L, idx);
  const std::string where = path.empty() ? "<root>" : path;
  switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN:
      out = Value::makeBool(lua_toboolean(L, idx) != 0);
      return true;
    case LUA_TNUMBER:
      if (lua_isinteger(L, idx)) {
        out = Value::makeInt(static_cast<std::int64_t>(lua_tointeger(L, idx)));
      } else {
        const double d = static_cast<double>(lua_tonumber(L, idx));
        if (!std::isfinite(d)) {
          job.error = where + ": number is not finite";
          return false;
        }
        out = Value::makeDouble(d);
      }
      return true;
    case LUA_TSTRING: {
      std::size_t n = 0;
      const char* s = lua_tolstring(L, idx, &n);
      out = Value::makeString(std::string(s, n));
      return true;
    }
    case LUA_TTABLE:
      break;
    default:
      job.error = where + ": unsupported value type '" + luaL_typename(L, idx) + "'";
      return false;
  }

  if (depth >= job.limits->maxDepth) {
    job.error = where + ": tables nested too deeply";
    return false;
  }
  if (!lua_checkstack(L, 4)) {
    job.error = where + ": stack limit";
    return false;
  }

  std::map<std::int64_t, Value> byIndex;
  std::vector<std::pair<std::string, Value>> byName;
  lua_pushnil(L);
  while (lua_next(L, idx) != 0) {
    if (++job.entries > job.limits->maxEntries) {
      lua_pop(L, 2);
      job.error = "config has too many entries";
      return false;
    }
    Value child;
    const int keyType = lua_type(L, -2);
    bool ok = false;
    if (keyType == LUA_TSTRING) {
      std::size_t n = 0;
      const char* s = lua_tolstring(L, -2, &n);
      std::string key(s, n);
      ok = convert(L, -1, depth + 1, path.empty() ? key : path + "." + key, job, child);
      if (ok) byName.emplace_back(std::move(key), std::move(child));
    } else if (keyType == LUA_TNUMBER && lua_isinteger(L, -2)) {
      const auto key = static_cast<std::int64_t>(lua_tointeger(L, -2));
      ok = convert(L, -1, depth + 1, path + "[" + std::to_string(key) + "]", job, child);
      if (ok) byIndex.emplace(key, std::move(child));
    } else {
      job.error = where + ": keys must be strings or integers";
    }
    if (!ok) {
      lua_pop(L, 2);
      return false;
    }
    lua_pop(L, 1);  // keep the key for lua_next
  }

  if (!byIndex.empty() && !byName.empty()) {
    job.error = where + ": table mixes list items and named keys";
    return false;
  }
  if (!byIndex.empty()) {
    Value list = Value::makeList();
    std::int64_t expect = 1;
    for (auto& [key, v] : byIndex) {
      if (key != expect++) {
        job.error = where + ": list must be numbered 1..n without gaps";
        return false;
      }
      list.push(std::move(v));
    }
    out = std::move(list);
    return true;
  }
  Value object = Value::makeObject();
  for (auto& [key, v] : byName) object.set(std::move(key), std::move(v));
  out = std::move(object);
  return true;
}

int runChunk(lua_State* L) {
  auto* job = static_cast<Job*>(lua_touserdata(L, 1));
  openSafeLibraries(L);

  std::string chunkName = "=";  // "=" makes Lua use the name as given in messages
  chunkName.append(job->name);
  if (luaL_loadbufferx(L, job->source.data(), job->source.size(), chunkName.c_str(), "t") != LUA_OK) {
    return lua_error(L);  // message is on the stack
  }
  lua_call(L, 0, 1);
  if (!lua_istable(L, -1)) return luaL_error(L, "config file must return a table");

  if (!convert(L, -1, 0, "", *job, job->result)) return luaL_error(L, "%s", job->error.c_str());
  return 0;
}

}  // namespace

LuaResult evaluateConfigChunk(std::string_view source, std::string_view chunkName, const LuaLimits& limits) {
  LuaResult result;
  if (source.size() > limits.maxSourceBytes) {
    result.error = "file is too large";
    return result;
  }
  if (!source.empty() && source.front() == LUA_SIGNATURE[0]) {
    result.error = "binary Lua chunks are not accepted";
    return result;
  }

  MemoryBudget memory;
  memory.limit = limits.maxMemoryBytes;
  InstructionBudget instructions;
  instructions.remaining = limits.maxInstructions;

  lua_State* L = lua_newstate(limitedAlloc, &memory);
  if (L == nullptr) {
    result.error = "memory limit exceeded";
    return result;
  }
  *static_cast<InstructionBudget**>(lua_getextraspace(L)) = &instructions;
  lua_sethook(L, countHook, LUA_MASKCOUNT, kHookStep);

  Job job;
  job.source = source;
  job.name = chunkName;
  job.limits = &limits;

  lua_pushcfunction(L, runChunk);
  lua_pushlightuserdata(L, &job);
  const int status = lua_pcall(L, 1, 0, 0);
  if (status == LUA_OK) {
    result.value = std::move(job.result);
  } else {
    const char* msg = lua_tostring(L, -1);
    result.error = msg ? msg : "unknown error";
    if (status == LUA_ERRMEM) result.error = "memory limit exceeded";
  }
  lua_close(L);
  return result;
}

}  // namespace phone::config
