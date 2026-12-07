/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "media.h"
#include "linux/dma-buf.h"
#include <gst/app/gstappsrc.h>
#include <gst/video/video.h>
#include <gst/video/video-info-dma.h>
#include <gst/allocators/gstdmabuf.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
static int fail(struct gp_media *p,int error,const char *message)
{(void)snprintf(p->error_message,sizeof(p->error_message),"%s",message);
 return error;
 }
static gboolean allocation(GstAppSink *sink,GstQuery *q,gpointer user)
{
    struct gp_media *p=user;
 (void)sink;
    if(GST_QUERY_TYPE(q)!=GST_QUERY_ALLOCATION)return FALSE;
    if(!gst_query_find_allocation_meta(q,GST_VIDEO_META_API_TYPE,NULL))
        gst_query_add_allocation_meta(q,GST_VIDEO_META_API_TYPE,NULL);
    g_atomic_int_inc(&p->allocation_queries);
 return TRUE;
}
static int plugins(struct gp_media *p)
{
    const char *paths[]={
      "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideoparsersbad.so",
      "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstv4l2codecs.so"};
    const char *names[]={"videoparsersbad","v4l2codecs"};
 GError *error=NULL;
    /* Do not scan camera/general-purpose plugins or fork a plugin scanner.
     * v4l2codecs itself enumerates media topology and codec entities; this is
     * device work and only allowed in the separately watched target run. */
    if(setenv("GST_PLUGIN_SYSTEM_PATH_1_0","",1) || setenv("GST_PLUGIN_PATH_1_0","",1) ||
       setenv("GST_REGISTRY_1_0","/dev/null",1) || setenv("GST_REGISTRY_UPDATE","no",1) ||
       setenv("GST_REGISTRY_FORK","no",1))return -errno;
    if(!gst_init_check(NULL,NULL,&error)){
        int e=fail(p,-ENODEV,error?error->message:"gst_init failed");
  g_clear_error(&error);
  return e;
    }
    for(unsigned i=0;i<2;++i){GstPlugin *plugin=gst_plugin_load_file(paths[i],&error);
  int ok;
        if(!plugin){int e=fail(p,-ENODEV,error?error->message:"plugin load failed");
   g_clear_error(&error);
   return e;
   }
        ok=gst_plugin_get_name(plugin) && gst_plugin_get_version(plugin) &&
            !strcmp(gst_plugin_get_name(plugin),names[i]) && !strcmp(gst_plugin_get_version(plugin),"1.26.2");
        gst_object_unref(plugin);
  if(!ok)return fail(p,-ENOTSUP,"unexpected pinned plugin identity/version");
    }
    return 0;
}
static int describe(struct gp_media *p,struct ld_source *out)
{
    GstBuffer *buffer;
 GstMemory *memory;
 GstCaps *caps;
 GstVideoMeta *meta;
 GstVideoCropMeta *crop;
    GstVideoInfoDmaDrm drm;
 const GstStructure *structure;
 const gchar *text;
 struct stat st,original_stat;
    gsize offset=0,maxsize=0,bytes;
 off_t fdbytes;
    int original;
    memset(out,0,sizeof(*out));
 out->fd=-1;
    if(!p->sample || p->released)return -EINVAL;
    buffer=gst_sample_get_buffer(p->sample);
 caps=gst_sample_get_caps(p->sample);
    if(!buffer || !caps || gst_caps_get_size(caps)!=1u || !gst_video_is_dma_drm_caps(caps) ||
       GST_BUFFER_FLAG_IS_SET(buffer,GST_BUFFER_FLAG_CORRUPTED))return fail(p,-ENOTSUP,"requires uncorrupted DMA_DRM sample");
    gst_video_info_dma_drm_init(&drm);
    if(!gst_video_info_dma_drm_from_caps(&drm,caps))return fail(p,-EINVAL,"DMA_DRM caps parse failed");
    structure=gst_caps_get_structure(caps,0);
 text=gst_structure_get_string(structure,"colorimetry");
    out->explicit_colorimetry=text!=NULL;
    out->bt601_limited=drm.vinfo.colorimetry.range==GST_VIDEO_COLOR_RANGE_16_235 &&
        drm.vinfo.colorimetry.matrix==GST_VIDEO_COLOR_MATRIX_BT601;
    out->progressive=GST_VIDEO_INFO_IS_INTERLACED(&drm.vinfo)?0:1;
    out->square_pixels=drm.vinfo.par_n==1 && drm.vinfo.par_d==1;
    if(drm.vinfo.fps_n!=60 || drm.vinfo.fps_d!=1)return fail(p,-ENOTSUP,"requires explicit60fps source timing");
    out->width=(uint32_t)drm.vinfo.width;
 out->height=(uint32_t)drm.vinfo.height;
    out->fourcc=drm.drm_fourcc;
 out->modifier=drm.drm_modifier;
    text=gst_structure_get_string(structure,"format");
    out->linear_caps=gst_caps_features_contains(gst_caps_get_features(caps,0),GST_CAPS_FEATURE_MEMORY_DMABUF) &&
        text && !strcmp(text,"DMA_DRM");
    out->memory_count=gst_buffer_n_memory(buffer);
    if(out->memory_count!=1u)return fail(p,-ENOTSUP,"requires exactly one producer memory");
    memory=gst_buffer_peek_memory(buffer,0);
 if(!memory || !gst_is_dmabuf_memory(memory))return -ENOTSUP;
    bytes=gst_memory_get_sizes(memory,&offset,&maxsize);
    if(!bytes || offset>maxsize || bytes>maxsize-offset || gst_buffer_get_size(buffer)!=bytes)return -EINVAL;
    meta=gst_buffer_get_video_meta(buffer);
 if(!meta)return fail(p,-ENOTSUP,"missing VideoMeta");
    out->plane_count=meta->n_planes;
    out->pitch[0]=(uint32_t)meta->stride[0];
 out->pitch[1]=(uint32_t)meta->stride[1];
    out->offset[0]=meta->offset[0];
 out->offset[1]=meta->offset[1];
    if(meta->n_planes!=2u || meta->format!=GST_VIDEO_FORMAT_NV12 || meta->flags!=GST_VIDEO_FRAME_FLAG_NONE ||
       (meta->width!=1080u && meta->width!=1088u) || meta->height!=1920u ||
       meta->stride[0]!=1088 || meta->stride[1]!=1088)return fail(p,-ENOTSUP,"unsupported actual VideoMeta layout");
    crop=gst_buffer_get_video_crop_meta(buffer);
    out->crop_x=crop?crop->x:0;
 out->crop_y=crop?crop->y:0;
    out->crop_width=crop?crop->width:out->width;
 out->crop_height=crop?crop->height:out->height;
    out->memory_offset=offset;
 out->memory_bytes=bytes;
    for(unsigned i=0;i<2;++i){
        if(meta->offset[i]>UINT64_MAX-(uint64_t)offset)return -EOVERFLOW;
        out->offset[i]=(uint64_t)offset+meta->offset[i];
  out->pitch[i]=(uint32_t)meta->stride[i];
    }
    original=gst_dmabuf_memory_get_fd(memory);
 if(original<0)return -EINVAL;
    if(p->dmabuf_fd<0){p->dmabuf_fd=fcntl(original,F_DUPFD_CLOEXEC,3);
  if(p->dmabuf_fd<0)return -errno;
  }
    if(fstat(p->dmabuf_fd,&st) || fstat(original,&original_stat))return -errno;
    if(st.st_dev!=original_stat.st_dev || st.st_ino!=original_stat.st_ino)return -ESTALE;
    fdbytes=lseek(p->dmabuf_fd,0,SEEK_END);
 if(fdbytes<=0)return -EINVAL;
    if(lseek(p->dmabuf_fd,0,SEEK_SET)!=0)return -EIO;
    out->fd=p->dmabuf_fd;
 out->fd_bytes=(uint64_t)fdbytes;
 out->storage_device=(uint64_t)st.st_dev;
 out->storage_inode=st.st_ino;
    out->generation=1;
 out->dmabuf=1;
 out->producer_complete=1;
 out->lease_held=1;
    /* Engine validates this descriptor before any import or GPU operation. */
    return 0;
}
static int start(struct gp_media *p)
{
 uint8_t *bytes=NULL;
 struct stat st,after;
 GstCaps *caps;
 GstAppSinkCallbacks callbacks={0};
 GstElementFactory *factory;
 gchar *video=NULL,*media=NULL;
 int e=-EIO;
 size_t used=0;
 if(p->started || p->finished)return -EALREADY;
 p->started=1;
 if(fstat(p->input_fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>64*1024*1024)return -EINVAL;
 bytes=g_malloc((gsize)st.st_size);
 if(!bytes)return -ENOMEM;
 while(used<(size_t)st.st_size){ssize_t n=pread(p->input_fd,bytes+used,(size_t)st.st_size-used,(off_t)used);
  if(n<=0)goto done;
  used+=(size_t)n;
  }
 if(fstat(p->input_fd,&after) || st.st_dev!=after.st_dev || st.st_ino!=after.st_ino || st.st_size!=after.st_size || st.st_mtim.tv_sec!=after.st_mtim.tv_sec || st.st_mtim.tv_nsec!=after.st_mtim.tv_nsec){e=-ESTALE;
  goto done;
  }
 e=plugins(p);
 if(e)goto done;
 p->pipeline=gst_pipeline_new("lumenos-gc520-file");
 p->loose[0]=g_object_new(GST_TYPE_APP_SRC,"format",GST_FORMAT_TIME,"block",FALSE,NULL);
 p->loose[1]=gst_element_factory_make("h264parse",NULL);
 p->loose[2]=gst_element_factory_make("v4l2slh264dec",NULL);
 p->loose[3]=g_object_new(GST_TYPE_APP_SINK,"sync",FALSE,"max-buffers",1u,"drop",FALSE,"wait-on-eos",FALSE,"enable-last-sample",FALSE,NULL);
 if(!p->pipeline || !p->loose[0] || !p->loose[1] || !p->loose[2] || !p->loose[3]){e=-ENODEV;
  goto done;
  }
 factory=gst_element_get_factory(p->loose[2]);
 if(!factory || !gst_plugin_feature_get_plugin_name(GST_PLUGIN_FEATURE(factory)) || strcmp(gst_plugin_feature_get_plugin_name(GST_PLUGIN_FEATURE(factory)),"v4l2codecs") || !g_object_class_find_property(G_OBJECT_GET_CLASS(p->loose[2]),"video-device")){e=-ENOTSUP;
  goto done;
  }
 g_object_get(p->loose[2],"video-device",&video,"media-device",&media,NULL);
 if(!video || strcmp(video,"/dev/video1")){e=-ENODEV;
  goto done;
  }
 p->sink=p->loose[3];
 callbacks.propose_allocation=allocation;
 gst_app_sink_set_callbacks(GST_APP_SINK(p->sink),&callbacks,p,NULL);
 caps=gst_caps_from_string("video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12");
 gst_app_sink_set_caps(GST_APP_SINK(p->sink),caps);
 gst_caps_unref(caps);
 /* A real file can hold multiple AUs in one buffer: parser finds boundaries.
  * No fixed corpus, expected hashes, guessed fps or per-AU fixture timestamps. */
 caps=gst_caps_from_string("video/x-h264,stream-format=byte-stream");
 gst_app_src_set_caps(GST_APP_SRC(p->loose[0]),caps);
 gst_caps_unref(caps);
 gst_app_src_set_max_bytes(GST_APP_SRC(p->loose[0]),(guint64)st.st_size);
 {GstElement *elements[4];
  GstBuffer *coded;
  memcpy(elements,p->loose,sizeof(elements));
  for(unsigned i=0;i<4;++i){if(!gst_bin_add(GST_BIN(p->pipeline),p->loose[i])){e=-EIO;
    goto done;
    }p->loose[i]=NULL;
   }
  if(!gst_element_link_many(elements[0],elements[1],elements[2],elements[3],NULL)){e=-ENOTSUP;
   goto done;
   }
  if(gst_element_set_state(p->pipeline,GST_STATE_PLAYING)==GST_STATE_CHANGE_FAILURE){e=-EIO;
   goto done;
   }
  coded=gst_buffer_new_allocate(NULL,(gsize)st.st_size,NULL);
  if(!coded){e=-ENOMEM;
   goto done;
   }
  if(gst_buffer_fill(coded,0,bytes,(gsize)st.st_size)!=(gsize)st.st_size){gst_buffer_unref(coded);
   e=-EIO;
   goto done;
   }
  GST_BUFFER_PTS(coded)=0;
  GST_BUFFER_DTS(coded)=0;
  if(gst_app_src_push_buffer(GST_APP_SRC(elements[0]),coded)!=GST_FLOW_OK || gst_app_src_end_of_stream(GST_APP_SRC(elements[0]))!=GST_FLOW_OK){e=-EIO;
   goto done;
   }
 }
 e=0;
done:g_free(bytes);
 g_free(video);
 g_free(media);
 return e;
}
static int pull(void *user,uint64_t index,struct ld_source *out,uint64_t *pts,uint64_t *generation)
{
 struct gp_media *p=user;
 GstBuffer *buffer;
 GstState state;
 int e;
 if(p->active || p->finished || index!=p->index || index==UINT64_MAX)return -EPROTO;
 if(!p->started){e=start(p);
  if(e)return e==-EAGAIN?-EIO:e;
  }
 p->sample=gst_app_sink_try_pull_sample(GST_APP_SINK(p->sink),0);
 if(!p->sample){GstBus *bus=gst_element_get_bus(p->pipeline);
  GstMessage *message=bus?gst_bus_pop_filtered(bus,GST_MESSAGE_ERROR):NULL;
  if(message){GError *error=NULL;
   gchar *debug=NULL;
   gst_message_parse_error(message,&error,&debug);
   e=fail(p,-EIO,error?error->message:"producer error");
   g_clear_error(&error);
   g_free(debug);
   gst_message_unref(message);
   }
  else if(gst_app_sink_is_eos(GST_APP_SINK(p->sink))){p->eos=1;
   e=LUMENOS_GC520_EOS;
   }else e=-EAGAIN;
  if(bus)gst_object_unref(bus);
  return e;
 }
 p->active=1;
 buffer=gst_sample_get_buffer(p->sample);
 if(!buffer || !GST_CLOCK_TIME_IS_VALID(GST_BUFFER_PTS(buffer)))return fail(p,-ENOTSUP,"missing source timing");
 p->pts=GST_BUFFER_PTS(buffer);
 p->generation=index+1u;
 if(gst_element_get_state(p->pipeline,&state,NULL,index?0:GST_SECOND)!=GST_STATE_CHANGE_SUCCESS || state!=GST_STATE_PLAYING || !g_atomic_int_get(&p->allocation_queries))return -EPROTO;
 e=describe(p,out);
 if(e)return e==-EAGAIN?-EIO:e;
 *pts=p->pts;
 *generation=p->generation;
 return 0;
}
static int release(void *user)
{
 struct gp_media *p=user;
 int e=0;
 if(p->dmabuf_fd>=0){int fd=p->dmabuf_fd;
  p->dmabuf_fd=-1;
  if(close(fd))e=-errno;
  }
 if(p->sample){gst_sample_unref(p->sample);
  p->sample=NULL;
  ++p->index;
  }
 p->active=0;
 return e;
}
static int finish(void *user,int require_eos)
{
 struct gp_media *p=user;
 int e=0;
 if(p->finished)return -EALREADY;
 if(p->active)return -EBUSY;
 if(require_eos && !p->eos)e=-EPROTO;
 if(p->pipeline && gst_element_set_state(p->pipeline,GST_STATE_NULL)!=GST_STATE_CHANGE_SUCCESS){p->stop_error=-EIO;
  return -EIO;
  }
 if(p->pipeline){gst_object_unref(p->pipeline);
  p->pipeline=NULL;
  }
 for(unsigned i=0;i<4;++i)if(p->loose[i]){gst_object_unref(p->loose[i]);
  p->loose[i]=NULL;
  }
 if(p->input_fd>=0){int fd=p->input_fd;
  p->input_fd=-1;
  if(close(fd) && !e)e=-errno;
  }
 p->finished=1;
 p->released=1;
 return e;
}
void gp_media_init(struct gp_media *p,int fd,struct lumenos_gc520_producer *api)
{memset(p,0,sizeof(*p));
 p->input_fd=fd;
 p->dmabuf_fd=-1;
 *api=(struct lumenos_gc520_producer){p,pull,release,finish};
 }
