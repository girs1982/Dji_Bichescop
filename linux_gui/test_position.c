#define main droneid_main
#include "app.c"
#undef main
#include <assert.h>

int main(void){
    g_autoptr(JsonObject) o=json_object_new();
    json_object_set_double_member(o,"latitude",1.25);
    json_object_set_double_member(o,"longitude",-2.5);
    double x,y;
    for(int v=1;v<=3;v++){
        json_object_set_int_member(o,"version",v);
        assert(position(o,&x,&y)==FIX && x==1.25 && y==-2.5);
    }
    json_object_set_int_member(o,"state_info",0);
    assert(position(o,&x,&y)==NO_FIX);
    json_object_set_int_member(o,"state_info",16384);
    assert(position(o,&x,&y)==FIX);
    json_object_set_double_member(o,"longitude",181);
    assert(position(o,&x,&y)==NO_FIX);
    json_object_set_boolean_member(o,"coordinates_valid",FALSE);
    json_object_set_int_member(o,"raw_i32_27",13952);
    json_object_set_int_member(o,"raw_i32_23",20056);
    assert(position(o,&x,&y)==ESTIMATE && fabs(x-.07993904)<5e-9 && fabs(y-.11491237)<5e-9);
    json_object_set_int_member(o,"raw_i32_27",INT32_MAX);
    assert(position(o,&x,&y)==NO_FIX);
    json_object_set_int_member(o,"raw_i32_27",0);
    json_object_set_int_member(o,"raw_i32_23",0);
    assert(position(o,&x,&y)==NO_FIX);
    json_object_set_int_member(o,"raw_i32_23",20056);
    json_object_set_string_member(o,"note","1001");
    assert(position(o,&x,&y)==NO_FIX);
}
