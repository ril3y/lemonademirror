/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include <gst/gst.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Native, core-only caps algebra. No element factory, codec, plugin loader,
 * allocator, device, GPU or pipeline API. Guarded separately from the runner. */
int main(int argc,char **argv)
{
    const char *old="video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12,width=1080,height=1920";
    const char *coded="video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12,width=1088,height=1920";
    const char *visible="video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12,width=1080,height=1920";
    const char *deny[]={"video/x-raw,format=NV12,width=1088,height=1920",
        "video/x-raw,format=DMA_DRM,drm-format=NV12,width=1088,height=1920",
        "video/x-raw(memory:DMABuf),format=NV12,width=1088,height=1920",
        "video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=AR24,width=1088,height=1920",
        "video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12:0x0600000000000001,width=1088,height=1920"};
    GstCaps *request,*previous,*capture,*final;GList *plugins;unsigned checks=0;GError *error=NULL;
    if(argc!=2 || strcmp(argv[1],"video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12"))return 2;
    if(setenv("GST_PLUGIN_SYSTEM_PATH_1_0","",1) || setenv("GST_PLUGIN_PATH_1_0","",1) ||
       setenv("GST_REGISTRY_1_0","/dev/null",1) || setenv("GST_REGISTRY_UPDATE","no",1) ||
       setenv("GST_REGISTRY_FORK","no",1))return 2;
    if(!gst_init_check(NULL,NULL,&error)){g_clear_error(&error);return 2;}
    plugins=gst_registry_get_plugin_list(gst_registry_get());
    for(GList *p=plugins;p;p=p->next)if(gst_plugin_get_filename(p->data)){gst_plugin_list_free(plugins);return 2;}
    gst_plugin_list_free(plugins);
    request=gst_caps_from_string(argv[1]);previous=gst_caps_from_string(old);
    capture=gst_caps_from_string(coded);final=gst_caps_from_string(visible);
    if(!request || !previous || !capture || !final)return 2;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"caps regression failed: %s\n",#x);return 1;}}while(0)
    CHECK(!gst_caps_can_intersect(previous,capture));
    CHECK(gst_caps_can_intersect(previous,final));
    CHECK(gst_caps_can_intersect(request,capture));
    CHECK(gst_caps_can_intersect(request,final));
    for(unsigned i=0;i<sizeof(deny)/sizeof(deny[0]);++i){GstCaps *c=gst_caps_from_string(deny[i]);
        CHECK(c!=NULL);CHECK(!gst_caps_can_intersect(request,c));gst_caps_unref(c);}
    /* Broader request geometry is intentional; ld_validate still rejects any
     * actual visible geometry other than the qualified portrait tuple. */
    {GstCaps *c=gst_caps_from_string("video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12,width=640,height=480");
     CHECK(c!=NULL);CHECK(gst_caps_can_intersect(request,c));gst_caps_unref(c);}
    gst_caps_unref(request);gst_caps_unref(previous);gst_caps_unref(capture);gst_caps_unref(final);gst_deinit();
    printf("{\"pass\":true,\"assertions\":%u,\"external_plugins_loaded\":false,\"device_execution\":false}\n",checks);
    return 0;
}
