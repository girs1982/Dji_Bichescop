#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#include <json-glib/json-glib.h>
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

int generate(FILE *out,unsigned model,int lat,int lon);

static GtkWidget *win,*panel[3],*maps[2],*status,*log_label,*stop[2];
static GtkWidget *lat,*lon,*gain,*duration,*forever,*model,*lna,*vga,*scan,*rx_freq;
static GtkWidget *radio_bar,*radio,*uri,*atten,*pluto_gain,*hack_gain,*hack_rx,*pluto_rx;
static gboolean is_pluto(void){return gtk_combo_box_get_active(GTK_COMBO_BOX(radio))==1;}
static void radio_changed(void){
    gboolean pluto=is_pluto();
    gtk_widget_set_visible(uri,pluto);
    gtk_widget_set_visible(hack_gain,!pluto);gtk_widget_set_visible(pluto_gain,pluto);
    gtk_widget_set_visible(hack_rx,!pluto);gtk_widget_set_visible(pluto_rx,pluto);
}
static GtkListStore *rows;
static JsonObject *models;
static GPid pid;
static gboolean tx,closing,setting,have_rx;
static double rx_lat,rx_lon;
static GtkWidget *gps_status,*preview;
enum Position { NO_FIX, FIX, ESTIMATE };
static enum Position rx_position;
static enum Position position(JsonObject *o,double *x,double *y){
    if(json_object_has_member(o,"note"))return NO_FIX;
    enum Position kind=FIX;
    if(json_object_has_member(o,"latitude")&&json_object_has_member(o,"longitude")&&
       json_object_get_boolean_member_with_default(o,"coordinates_valid",
           (json_object_get_int_member_with_default(o,"state_info",0x4000)&0x4000)!=0)){
        *x=json_object_get_double_member(o,"latitude");*y=json_object_get_double_member(o,"longitude");
    }else if(json_object_get_int_member_with_default(o,"version",0)==3&&
             json_object_has_member(o,"raw_i32_27")&&json_object_has_member(o,"raw_i32_23")){
        *x=json_object_get_int_member(o,"raw_i32_27")/174533.0;
        *y=json_object_get_int_member(o,"raw_i32_23")/174533.0;
        kind=ESTIMATE;
    }else return NO_FIX;
    return (*x||*y)&&fabs(*x)<=90&&fabs(*y)<=180?kind:NO_FIX;
}
static unsigned count,timer;
static char *iq_path;
#define VALUE(x) gtk_spin_button_get_value(GTK_SPIN_BUTTON(x))
#define INTVAL(x) gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(x))
#define TEXT(w,s) gtk_label_set_text(GTK_LABEL(w),s)

static void locate(int n,double x,double y){
    char js[96];
    snprintf(js,sizeof(js),"if(typeof locate==='function')locate([%.8f,%.8f],%s)",x,y,!n&&rx_position==ESTIMATE?"true":"false");
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(maps[n]),js,-1,NULL,NULL,NULL,NULL,NULL);
}
static void move_pin(void){if(!setting)locate(1,VALUE(lat),VALUE(lon));}
static void title_changed(WebKitWebView *view,GParamSpec *spec,gpointer data){
    (void)spec;
    int n=GPOINTER_TO_INT(data);
    const char *s=webkit_web_view_get_title(view);
    if(!s)return;
    if(!strcmp(s,"ready")){
        if(n)move_pin();else if(have_rx)locate(0,rx_lat,rx_lon);
        return;
    }
    double x,y;int end=0;
    if(!n||pid||sscanf(s,"[%lf,%lf]%n",&x,&y,&end)!=2||!end||s[end]||
       !isfinite(x)||!isfinite(y)||fabs(x)>90||fabs(y)>180)return;
    setting=TRUE;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(lat),x);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(lon),y);
    setting=FALSE;move_pin();
}
static GtkTextBuffer *details;
static GtkTreeSelection *selection_rx;
static char *describe(JsonObject *o,const char *name,const char *stamp,const char *x,const char *y){
    GString *s=g_string_new(NULL);
    g_string_append_printf(s,"%s  ·  №%lld\n%s",name,
        (long long)json_object_get_int_member(o,"sequence_number"),stamp);
    gint64 hz=json_object_get_int_member(o,"frequency");
    if(hz)g_string_append_printf(s,"  ·  %.3f МГц",hz/1e6);
    else g_string_append(s,"  ·  Запись");
    g_string_append_printf(s,"\n%s\n\n",json_object_get_string_member(o,"serial_number"));
    if(*x)g_string_append_printf(s,"Широта   %s\nДолгота  %s\n",x,y);
    else if(json_object_has_member(o,"raw_i32_23")&&!json_object_has_member(o,"note")){
        g_string_append_printf(s,"GPS v3: координаты не подтверждены\nПо разметке v2, не для навигации:\nШирота   %.8f\nДолгота  %.8f\n",
            json_object_get_int_member(o,"raw_i32_27")/174533.0,json_object_get_int_member(o,"raw_i32_23")/174533.0);
    }else g_string_append(s,"Нет достоверных координат\n");
    g_string_append(s,"\nПОЛЯ ПАКЕТА\n");
    g_autoptr(GList) keys=json_object_get_members(o);
    for(GList *k=keys;k;k=k->next){
        const char *key=k->data;
        if(!strcmp(key,"frame_hex"))continue;
        g_autofree char *value=json_to_string(json_object_get_member(o,key),FALSE);
        g_string_append_printf(s,"%-17s %s\n",key,value);
    }
    const char *hex=json_object_get_string_member_with_default(o,"frame_hex","");
    size_t n=strlen(hex)/2;
    g_string_append_printf(s,"\nHEX  ·  %zu байт",n);
    for(size_t i=0;i<n;i++){
        if(i%8==0)g_string_append_printf(s,"\n%04zx  ",i);
        g_string_append_printf(s,"%.2s ",hex+2*i);
    }
    return g_string_free(s,FALSE);
}
static void selected(GtkTreeSelection *selection,gpointer data){
    (void)data;
    GtkTreeIter it;GtkTreeModel *m;
    if(!gtk_tree_selection_get_selected(selection,&m,&it)){
        m=GTK_TREE_MODEL(rows);
        if(!gtk_tree_model_get_iter_first(m,&it))return;
    }
    g_autofree char *text=NULL;
    int kind;
    gtk_tree_model_get(m,&it,6,&text,7,&kind,8,&rx_lat,9,&rx_lon,-1);
    gtk_text_buffer_set_text(details,text,-1);
    rx_position=kind;
    have_rx=kind==FIX||(kind==ESTIMATE&&gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(preview)));
    gtk_widget_set_sensitive(preview,kind==ESTIMATE);
    gtk_widget_set_name(gps_status,kind==ESTIMATE?"warning":"gps");
    TEXT(gps_status,kind==FIX?"GPS  ·  Координаты пакета":kind==ESTIMATE?"GPS v3  ·  Не подтверждено":"GPS  ·  Нет координат");
    if(have_rx)locate(0,rx_lat,rx_lon);
    else webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(maps[0]),"if(typeof locate==='function')locate(null)",-1,NULL,NULL,NULL,NULL,NULL);
}
static void packet(const char *line){
    g_autoptr(JsonParser) parser=json_parser_new();
    if(!json_parser_load_from_data(parser,line,-1,NULL))return;
    JsonObject *o=json_node_get_object(json_parser_get_root(parser));
    if(!o||!json_object_get_boolean_member(o,"crc_valid"))return;
    double x=0,y=0;
    enum Position kind=position(o,&x,&y);
    char xs[32]="",ys[32]="",freq[32],id[24];
    if(kind==FIX){
        snprintf(xs,sizeof(xs),"%.6f",x);snprintf(ys,sizeof(ys),"%.6f",y);
    }
    gint64 hz=json_object_get_int_member(o,"frequency");
    if(hz)snprintf(freq,sizeof(freq),"%g",hz/1e6);else freq[0]=0;
    snprintf(id,sizeof(id),"%d",(int)json_object_get_int_member(o,"device_type"));
    const char *name=json_object_get_string_member_with_default(o,"note",json_object_get_string_member_with_default(models,id,"DJI"));
    const char *serial=json_object_get_string_member(o,"serial_number");
    g_autoptr(GDateTime) now=g_date_time_new_now_local();
    g_autofree char *stamp=g_date_time_format(now,"%F %T");
    GtkTreeIter it;
    g_autofree char *text=describe(o,name,stamp,xs,ys);
    gtk_list_store_insert_with_values(rows,&it,0,0,stamp,1,name,2,xs,3,ys,4,freq,5,serial,6,text,7,kind,8,x,9,y,-1);
    if(!gtk_tree_selection_count_selected_rows(selection_rx))selected(selection_rx,NULL);
    if(++count>500&&gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(rows),&it,NULL,500))gtk_list_store_remove(rows,&it);
    FILE *f=fopen("receptions.csv","a");
    if(!f){TEXT(log_label,g_strerror(errno));return;}
    if(ftell(f)==0)fputs("datetime,model,latitude,longitude,MHz,serial\n",f);
    fprintf(f,"%s,%s,%s,%s,%s,\"",stamp,name,xs,ys,freq);
    if(*serial&&strchr("=+-@\t\r",*serial))fputc('\'',f);
    for(;*serial;serial++){if(*serial=='"')fputc('"',f);fputc(*serial,f);}
    fputs("\"\n",f);
    int failed=ferror(f);failed|=fclose(f);
    g_autofree char *msg=g_strdup_printf("Принято: %u   ·   %s",count,failed?"Ошибка записи CSV":"receptions.csv");
    TEXT(log_label,msg);
}
static gboolean read_line(GIOChannel *io,GIOCondition cond,gpointer data){
    (void)cond;(void)data;
    for(;;){
        g_autofree char *line=NULL;
        GIOStatus rc=g_io_channel_read_line(io,&line,NULL,NULL,NULL);
        if(rc==G_IO_STATUS_AGAIN)return G_SOURCE_CONTINUE;
        if(rc!=G_IO_STATUS_NORMAL)return G_SOURCE_REMOVE;
        g_strchomp(line);
        if(*line=='{'&&!tx)packet(line);else if(*line)TEXT(status,line);
    }
}
static void busy(gboolean active){
    gtk_widget_set_sensitive(radio_bar,!active);
    for(int i=0;i<3;i++)gtk_widget_set_sensitive(panel[i],!active);
    gtk_widget_set_sensitive(maps[1],!active);
    gtk_button_set_label(GTK_BUTTON(stop[0]),active&&tx?"Стоп TX":"Остановить приём");
    for(int i=0;i<2;i++)gtk_widget_set_sensitive(stop[i],active);
}
static void cleanup(void){if(iq_path){unlink(iq_path);g_clear_pointer(&iq_path,g_free);}}
static void done(GPid child,int code,gpointer data){
    (void)data;
    if(timer){g_source_remove(timer);timer=0;}
    g_spawn_close_pid(child);pid=0;cleanup();busy(FALSE);
    if(closing){gtk_main_quit();return;}
    const char *last=gtk_label_get_text(GTK_LABEL(status));
    gboolean ok=(WIFEXITED(code)&&(WEXITSTATUS(code)==0||(tx&&WEXITSTATUS(code)==124)))||
                (WIFSIGNALED(code)&&WTERMSIG(code)==SIGINT);
    g_autofree char *s=g_strdup_printf("%s   ·   %.180s",ok?"Остановлено":"Ошибка",last);
    TEXT(status,s);
}
static gboolean force_stop(gpointer data){
    (void)data;timer=0;if(pid)kill(-pid,SIGKILL);return G_SOURCE_REMOVE;
}
static void halt(void){
    if(!pid||timer)return;
    TEXT(status,"Остановка…");kill(-pid,SIGINT);
    timer=g_timeout_add(2500,force_stop,NULL);
}
static gboolean close_window(GtkWidget *w,GdkEvent *e,gpointer data){
    (void)w;(void)e;(void)data;
    if(pid){closing=TRUE;halt();return TRUE;}
    gtk_main_quit();return FALSE;
}
static void session(gpointer data){(void)data;setsid();dup2(STDOUT_FILENO,STDERR_FILENO);}
static void launch(char **args,gboolean sending){
    if(pid)return;
    int fd;g_autoptr(GError) error=NULL;
    tx=sending;
    if(!g_spawn_async_with_pipes(NULL,args,NULL,G_SPAWN_SEARCH_PATH|G_SPAWN_DO_NOT_REAP_CHILD,
        session,NULL,&pid,NULL,&fd,NULL,&error)){
        TEXT(status,error->message);cleanup();return;
    }
    busy(TRUE);TEXT(status,tx?"Передача TEST…":is_pluto()?"Подключение PlutoSDR…":"Приём HackRF…");
    GIOChannel *io=g_io_channel_unix_new(fd);
    g_io_channel_set_close_on_unref(io,TRUE);
    g_io_channel_set_flags(io,g_io_channel_get_flags(io)|G_IO_FLAG_NONBLOCK,NULL);
    g_io_add_watch(io,G_IO_IN|G_IO_HUP|G_IO_ERR,read_line,NULL);
    g_io_channel_unref(io);
    g_child_watch_add_full(G_PRIORITY_DEFAULT_IDLE,pid,done,NULL,NULL);
}
static void receive(void){
    char *hz=(char *)gtk_combo_box_get_active_id(GTK_COMBO_BOX(rx_freq));
    if(is_pluto()){
        char *args[]={"./pluto","rx",(char *)gtk_entry_get_text(GTK_ENTRY(uri)),hz,NULL};
        launch(args,FALSE);return;
    }
    char a[12],b[12];
    snprintf(a,sizeof(a),"%d",INTVAL(lna));snprintf(b,sizeof(b),"%d",INTVAL(vga));
    char *args[]={"../native/droneid_rx","--sample-rate","15360000","--lna-gain",a,"--gain",b,"--frequency",hz,NULL};
    if(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(scan)))args[7]=NULL;
    launch(args,FALSE);
}
int tx_duration_ok(long seconds);
static void duration_mode(void){
    gtk_widget_set_sensitive(duration,!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(forever)));
}
static void transmit(void){
    if(pid)return;
    double x=VALUE(lat),y=VALUE(lon);
    int ix=lround(x*174533),iy=lround(y*174533);
    if(!ix&&!iy){TEXT(status,"Задайте ненулевые координаты");return;}
    const char *id=gtk_combo_box_get_active_id(GTK_COMBO_BOX(model));
    if(!id)return;
    int infinite=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(forever));
    int sec=infinite?0:INTVAL(duration),db=is_pluto()?-INTVAL(atten):INTVAL(gain);
    if(!tx_duration_ok(sec)){TEXT(status,"Недопустимая длительность");return;}
    char how[32];
    if(sec)snprintf(how,sizeof how,"%d с",sec);else snprintf(how,sizeof how,"%s","бесконечно");
    GtkWidget *dialog=gtk_message_dialog_new(GTK_WINDOW(win),GTK_DIALOG_MODAL,GTK_MESSAGE_WARNING,GTK_BUTTONS_OK_CANCEL,
        "Экранированный бокс закрыт?\nTEST • %s • %.6f, %.6f • %d дБ • %s",json_object_get_string_member(models,id),x,y,db,how);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog),GTK_RESPONSE_CANCEL);
    int response=gtk_dialog_run(GTK_DIALOG(dialog));gtk_widget_destroy(dialog);
    if(response!=GTK_RESPONSE_OK)return;
    g_autoptr(GError) err=NULL;
    int fd=g_file_open_tmp("droneid-XXXXXX",&iq_path,&err);
    if(fd<0){TEXT(status,err->message);return;}
    FILE *f=fdopen(fd,"wb");
    if(!f){close(fd);cleanup();TEXT(status,"Ошибка временного файла");return;}
    int ok=generate(f,atoi(id),ix,iy);ok&=fclose(f)==0;
    if(!ok){cleanup();TEXT(status,"Ошибка генерации IQ");return;}
    char seconds[12],power[12];snprintf(seconds,sizeof(seconds),"%d",sec);snprintf(power,sizeof(power),"%d",db);
    if(is_pluto()){
        snprintf(power,sizeof(power),"%d",-db);
        char *args[]={"./pluto","tx",(char *)gtk_entry_get_text(GTK_ENTRY(uri)),seconds,power,iq_path,NULL};
        launch(args,TRUE);return;
    }
    if(!sec){
        char *args[]={"hackrf_transfer","-t",iq_path,"-R","-s","15360000",
            "-b","12000000","-f","2414500000","-x",power,"-a","0","-p","0",NULL};
        launch(args,TRUE);return;
    }
    char *args[]={"timeout","-s","INT","-k","2",seconds,"hackrf_transfer","-t",iq_path,"-R","-s","15360000",
        "-b","12000000","-f","2414500000","-x",power,"-a","0","-p","0",NULL};
    launch(args,TRUE);
}
static GtkWidget *add(GtkWidget *box,GtkWidget *child,int grow){
    gtk_box_pack_start(GTK_BOX(box),child,grow,TRUE,0);return child;
}
static GtkWidget *bar(GtkWidget *parent){
    GtkWidget *b=add(parent,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    gtk_container_set_border_width(GTK_CONTAINER(b),8);return b;
}
static GtkWidget *spin(GtkWidget *b,const char *label,double lo,double hi,double step,double val){
    add(b,gtk_label_new(label),0);GtkWidget *s=add(b,gtk_spin_button_new_with_range(lo,hi,step),0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s),val);return s;
}
static GtkWidget *button(GtkWidget *b,const char *s,GCallback fn){
    GtkWidget *w=add(b,gtk_button_new_with_label(s),0);g_signal_connect(w,"clicked",fn,NULL);return w;
}
static void load_map(GtkWidget *page,int n){
    maps[n]=add(page,webkit_web_view_new(),1);gtk_widget_set_size_request(maps[n],480,265);
    g_signal_connect(maps[n],"notify::title",G_CALLBACK(title_changed),GINT_TO_POINTER(n));
    g_autofree char *html=NULL;
    if(!g_file_get_contents("map.html",&html,NULL,NULL))g_error("Нет map.html");
    GString *s=g_string_new(html);
    const char *key=g_getenv("YANDEX_MAPS_API_KEY");
    g_autofree char *escaped=g_uri_escape_string(key?key:"",NULL,FALSE);
    g_string_replace(s,"TX_MODE",n?"true":"false",0);g_string_replace(s,"MAP_KEY",escaped,0);
    webkit_web_view_load_html(WEBKIT_WEB_VIEW(maps[n]),s->str,"http://localhost/");g_string_free(s,TRUE);
}
int main(int argc,char **argv){
    gtk_init(&argc,&argv);setlocale(LC_NUMERIC,"C");
    g_autofree char *exe=g_file_read_link("/proc/self/exe",NULL);
    g_autofree char *dir=g_path_get_dirname(exe);
    if(chdir(dir))return 1;
    g_autoptr(JsonParser) parser=json_parser_new();
    if(!json_parser_load_from_file(parser,"models.json",NULL))return 1;
    models=json_node_get_object(json_parser_get_root(parser));
    win=gtk_window_new(GTK_WINDOW_TOPLEVEL);gtk_window_set_title(GTK_WINDOW(win),"Drone-ID  /  HackRF + PlutoSDR");
    gtk_window_set_default_size(GTK_WINDOW(win),1240,800);
    g_autoptr(GtkCssProvider) css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window, notebook, notebook > stack {background:#edf2f7;color:#193049;}"
        "#top {background:#11263d;color:#eef8ff;} #brand {font:bold 17px sans-serif;letter-spacing:2px;color:#67e8d1;}"
        "notebook > header {background:white;border:0;} notebook tab {padding:8px 18px;color:#50657d;}"
        "notebook tab:checked {color:#00695e;box-shadow:inset 0 -3px #008976;}"
        "button,entry,spinbutton {border-radius:7px;} #start {background:#007c70;color:white;border:0;text-shadow:none;font-weight:bold;}"
        "#start:hover {background:#00695e;} #start:disabled {background:#627d85;}"
        "#inspector, #inspector text {background:#152c43;color:#daeaf7;} #inspector label {color:#e2eef9;}"
        "#inspector button label {color:#16334a;} #inspector button {background:#d6e8f4;text-shadow:none;}"
        "#inspector text selection {background:#087d76;color:white;} #gps {color:#006f62;font-weight:bold;}"
        "#warning {color:#984400;font-weight:bold;} treeview {background:white;color:#1c344b;}"
        "treeview:selected {background:#c9f1ea;color:#004e46;} treeview header button {background:#dfe9f1;color:#334c64;text-shadow:none;}"
        "#footer {background:#11263d;color:#c0d8e9;}",-1,NULL);
    gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(win),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_signal_connect(win,"delete-event",G_CALLBACK(close_window),NULL);
    GtkWidget *layout=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);gtk_container_add(GTK_CONTAINER(win),layout);
    GtkWidget *top=bar(layout);gtk_widget_set_name(top,"top");
    GtkWidget *brand=add(top,gtk_label_new("DRONE-ID"),1);
    gtk_widget_set_name(brand,"brand");gtk_label_set_xalign(GTK_LABEL(brand),0);
    add(top,gtk_label_new("15,36 MS/s     │ "),0);
    radio_bar=add(top,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    add(radio_bar,gtk_label_new("SDR"),0);
    radio=add(radio_bar,gtk_combo_box_text_new(),0);
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(radio),"HackRF");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(radio),"PlutoSDR");
    gtk_combo_box_set_active(GTK_COMBO_BOX(radio),0);
    uri=add(radio_bar,gtk_entry_new(),0);
    gtk_entry_set_text(GTK_ENTRY(uri),"usb:");
    gtk_widget_set_tooltip_text(uri,"USB: usb:   |   IIO: ip:192.168.2.1");
    GtkWidget *tabs=add(layout,gtk_notebook_new(),1);
    GtkWidget *rx=gtk_box_new(GTK_ORIENTATION_VERTICAL,0),*send=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs),rx,gtk_label_new("  Приём  /  RX  "));
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs),send,gtk_label_new("  Передача  /  TEST TX  "));
    GtkWidget *line=bar(rx),*b=panel[0]=add(line,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    rx_freq=add(b,gtk_combo_box_text_new(),0);
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(rx_freq),"2414500000","2414,5 МГц");
    gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(rx_freq),"2444500000","2444,5 МГц");
    gtk_combo_box_set_active(GTK_COMBO_BOX(rx_freq),0);
    hack_rx=add(b,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    pluto_rx=add(b,gtk_label_new("AGC   ·   Приём блоками, возможны пропуски"),0);
    scan=add(hack_rx,gtk_check_button_new_with_label("Сканировать"),0);
    lna=spin(hack_rx,"LNA, дБ",0,40,8,24);vga=spin(hack_rx,"VGA, дБ",0,62,2,16);
    gtk_widget_set_name(button(b,"Начать приём",G_CALLBACK(receive)),"start");stop[0]=button(line,"Остановить приём",G_CALLBACK(halt));
    GtkWidget *split=add(rx,gtk_paned_new(GTK_ORIENTATION_HORIZONTAL),1);
    GtkWidget *left=gtk_box_new(GTK_ORIENTATION_VERTICAL,0),*right=gtk_box_new(GTK_ORIENTATION_VERTICAL,0);
    gtk_paned_pack1(GTK_PANED(split),left,TRUE,TRUE);
    gtk_paned_pack2(GTK_PANED(split),right,FALSE,TRUE);
    gtk_widget_set_name(right,"inspector");
    GtkWidget *header=bar(right);
    gtk_label_set_xalign(GTK_LABEL(add(header,gtk_label_new("ДАННЫЕ ПАКЕТА"),1)),0);
    GtkWidget *latest=add(header,gtk_button_new_with_label("К последнему"),0);
    GtkWidget *view=gtk_text_view_new(),*pane=add(right,gtk_scrolled_window_new(NULL,NULL),1);
    gtk_widget_set_size_request(pane,350,-1);
    gtk_container_add(GTK_CONTAINER(pane),view);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view),FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(view),TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view),GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view),12);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view),12);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view),10);
    gtk_text_view_set_pixels_below_lines(GTK_TEXT_VIEW(view),3);
    details=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    gtk_text_buffer_set_text(details,"Ожидание пакета с верной CRC…\nВыберите строку для просмотра.",-1);
    GtkWidget *mapbar=bar(left);
    gps_status=add(mapbar,gtk_label_new("GPS  ·  Ожидание пакета"),1);
    gtk_label_set_xalign(GTK_LABEL(gps_status),0);
    preview=add(mapbar,gtk_check_button_new_with_label("Показать оценку v3"),0);
    gtk_widget_set_sensitive(preview,FALSE);
    gtk_widget_set_tooltip_text(preview,"Поля v3 по разметке v2. Это не подтверждённая позиция дрона.");
    load_map(left,0);
    rows=gtk_list_store_new(10,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_STRING,G_TYPE_INT,G_TYPE_DOUBLE,G_TYPE_DOUBLE);
    GtkWidget *table=gtk_tree_view_new_with_model(GTK_TREE_MODEL(rows));
    const char *labels[]={"Время","Модель","Широта","Долгота","МГц","Серийный номер"};
    for(int i=0;i<6;i++){
        GtkTreeViewColumn *c=gtk_tree_view_column_new_with_attributes(labels[i],gtk_cell_renderer_text_new(),"text",i,NULL);
        gtk_tree_view_column_set_expand(c,TRUE);gtk_tree_view_append_column(GTK_TREE_VIEW(table),c);
    }
    selection_rx=gtk_tree_view_get_selection(GTK_TREE_VIEW(table));
    g_signal_connect(selection_rx,"changed",G_CALLBACK(selected),NULL);
    g_signal_connect_swapped(preview,"toggled",G_CALLBACK(selected),selection_rx);
    g_signal_connect_swapped(latest,"clicked",G_CALLBACK(gtk_tree_selection_unselect_all),selection_rx);
    GtkWidget *scroll=add(left,gtk_scrolled_window_new(NULL,NULL),0);
    gtk_widget_set_size_request(scroll,-1,175);gtk_container_add(GTK_CONTAINER(scroll),table);
    log_label=add(bar(rx),gtk_label_new("Нет пакетов   ·   receptions.csv"),0);
    line=bar(send);b=panel[1]=add(line,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    model=add(b,gtk_combo_box_text_new(),0);
    g_autoptr(GList) keys=json_object_get_members(models);
    for(GList *k=keys;k;k=k->next)gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(model),k->data,json_object_get_string_member(models,k->data));
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(model),"68");
    hack_gain=add(b,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    pluto_gain=add(b,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8),0);
    gain=spin(hack_gain,"TX, дБ",0,47,1,0);atten=spin(pluto_gain,"Ослабление, дБ",0,89,1,60);
    forever=add(b,gtk_check_button_new_with_label("Бесконечно"),0);
    g_signal_connect(forever,"toggled",G_CALLBACK(duration_mode),NULL);
    duration=spin(b,"Секунды",1,9999999,1,10);
    gtk_entry_set_width_chars(GTK_ENTRY(duration),8);
    button(b,"Передать TEST",G_CALLBACK(transmit));stop[1]=button(line,"Стоп",G_CALLBACK(halt));
    b=panel[2]=bar(send);lat=spin(b,"Широта",-90,90,.000001,55.7558);lon=spin(b,"Долгота",-180,180,.000001,37.6173);
    add(b,gtk_label_new("Клик по карте или перетаскивание дрона"),0);
    g_signal_connect(lat,"value-changed",G_CALLBACK(move_pin),NULL);g_signal_connect(lon,"value-changed",G_CALLBACK(move_pin),NULL);
    load_map(send,1);
    add(bar(send),gtk_label_new("Синтетический TEST   ·   2414,5 МГц   ·   Только в закрытом экранированном боксе"),1);
    GtkWidget *footer=bar(layout);gtk_widget_set_name(footer,"footer");
    status=add(footer,gtk_label_new("Готово к приёму"),1);
    gtk_label_set_xalign(GTK_LABEL(status),0);gtk_label_set_ellipsize(GTK_LABEL(status),PANGO_ELLIPSIZE_END);
    busy(FALSE);gtk_widget_show_all(win);
    g_signal_connect(radio,"changed",G_CALLBACK(radio_changed),NULL);radio_changed();
    if(argc==3&&!strcmp(argv[1],"--replay")){
        char *args[]={"../native/droneid_rx","--input",argv[2],"--format","cs8","--sample-rate","15360000",NULL};
        launch(args,FALSE);
    }
    gtk_main();return 0;
}
