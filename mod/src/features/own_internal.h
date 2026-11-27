#pragma once
#include "../core/il2cpp.h"
#include "../game/players.h"
#include "own_api.h"
#define OF(type,obj,off) (*(type *)((unsigned char *)(obj)+(off)))
Il2CppClass *own_class(void *object);
const MethodInfo *own_method(Il2CppClass *klass,const char *name,int argc);
void *own_invoke(const MethodInfo *method,void *self,void **args,bool *ok);
void *own_game(void);
void *own_singleton(const char *ns,const char *name);
int own_count(void *list);
void *own_item(void *list,int index);
bool own_call(void *object,const char *name,int argc,void **args);
bool own_publish(void *event,bool network);
unsigned own_present(void);
