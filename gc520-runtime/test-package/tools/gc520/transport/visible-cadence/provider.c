/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L
#include "provider.h"
#include "../stream/corpus.h"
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
static int fail(struct ld_gst *p,int error,const char *message)
{(void)snprintf(p->error_message,sizeof(p->error_message),"%s",message);return error;}
static gboolean allocation(GstAppSink *sink,GstQuery *q,gpointer user)
{
    struct ld_gst *p=user;(void)sink;
    if(GST_QUERY_TYPE(q)!=GST_QUERY_ALLOCATION)return FALSE;
    if(!gst_query_find_allocation_meta(q,GST_VIDEO_META_API_TYPE,NULL))
        gst_query_add_allocation_meta(q,GST_VIDEO_META_API_TYPE,NULL);
    g_atomic_int_inc(&p->allocation_queries);return TRUE;
}
static int plugins(struct ld_gst *p)
{
    const char *paths[]={
      "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstvideoparsersbad.so",
      "/usr/lib/aarch64-linux-gnu/gstreamer-1.0/libgstv4l2codecs.so"};
    const char *names[]={"videoparsersbad","v4l2codecs"};GError *error=NULL;
    /* Do not scan camera/general-purpose plugins or fork a plugin scanner.
     * v4l2codecs itself enumerates media topology and codec entities; this is
     * device work and only allowed in the separately watched target run. */
    if(setenv("GST_PLUGIN_SYSTEM_PATH_1_0","",1) || setenv("GST_PLUGIN_PATH_1_0","",1) ||
       setenv("GST_REGISTRY_1_0","/dev/null",1) || setenv("GST_REGISTRY_UPDATE","no",1) ||
       setenv("GST_REGISTRY_FORK","no",1))return -errno;
    if(!gst_init_check(NULL,NULL,&error)){
        int e=fail(p,-ENODEV,error?error->message:"gst_init failed");g_clear_error(&error);return e;
    }
    for(unsigned i=0;i<2;++i){GstPlugin *plugin=gst_plugin_load_file(paths[i],&error);int ok;
        if(!plugin){int e=fail(p,-ENODEV,error?error->message:"plugin load failed");g_clear_error(&error);return e;}
        ok=gst_plugin_get_name(plugin) && gst_plugin_get_version(plugin) &&
            !strcmp(gst_plugin_get_name(plugin),names[i]) && !strcmp(gst_plugin_get_version(plugin),"1.26.2");
        gst_object_unref(plugin);if(!ok)return fail(p,-ENOTSUP,"unexpected pinned plugin identity/version");
    }
    return 0;
}
static int describe(struct ld_gst *p,struct ld_source *out)
{
    GstBuffer *buffer;GstMemory *memory;GstCaps *caps;GstVideoMeta *meta;GstVideoCropMeta *crop;
    GstVideoInfoDmaDrm drm;const GstStructure *structure;const gchar *text;struct stat st,original_stat;
    gsize offset=0,maxsize=0,bytes;off_t fdbytes;gchar *caps_string;
    int original;
    memset(out,0,sizeof(*out));out->fd=-1;
    if(!p->sample || p->released)return -EINVAL;
    buffer=gst_sample_get_buffer(p->sample);caps=gst_sample_get_caps(p->sample);
    if(!buffer || !caps || gst_caps_get_size(caps)!=1u || !gst_video_is_dma_drm_caps(caps) ||
       GST_BUFFER_FLAG_IS_SET(buffer,GST_BUFFER_FLAG_CORRUPTED))return fail(p,-ENOTSUP,"requires uncorrupted DMA_DRM sample");
    caps_string=gst_caps_to_string(caps);if(!caps_string)return -ENOMEM;
    (void)snprintf(p->caps,sizeof(p->caps),"%s",caps_string);g_free(caps_string);
    gst_video_info_dma_drm_init(&drm);
    if(!gst_video_info_dma_drm_from_caps(&drm,caps))return fail(p,-EINVAL,"DMA_DRM caps parse failed");
    structure=gst_caps_get_structure(caps,0);text=gst_structure_get_string(structure,"colorimetry");
    out->explicit_colorimetry=text!=NULL;
    out->bt601_limited=drm.vinfo.colorimetry.range==GST_VIDEO_COLOR_RANGE_16_235 &&
        drm.vinfo.colorimetry.matrix==GST_VIDEO_COLOR_MATRIX_BT601;
    out->progressive=GST_VIDEO_INFO_IS_INTERLACED(&drm.vinfo)?0:1;
    out->square_pixels=drm.vinfo.par_n==1 && drm.vinfo.par_d==1;
    out->width=(uint32_t)drm.vinfo.width;out->height=(uint32_t)drm.vinfo.height;
    out->fourcc=drm.drm_fourcc;out->modifier=drm.drm_modifier;
    text=gst_structure_get_string(structure,"format");
    out->linear_caps=gst_caps_features_contains(gst_caps_get_features(caps,0),GST_CAPS_FEATURE_MEMORY_DMABUF) &&
        text && !strcmp(text,"DMA_DRM");
    out->memory_count=gst_buffer_n_memory(buffer);
    if(out->memory_count!=1u)return fail(p,-ENOTSUP,"requires exactly one producer memory");
    memory=gst_buffer_peek_memory(buffer,0);if(!memory || !gst_is_dmabuf_memory(memory))return -ENOTSUP;
    bytes=gst_memory_get_sizes(memory,&offset,&maxsize);
    if(!bytes || offset>maxsize || bytes>maxsize-offset || gst_buffer_get_size(buffer)!=bytes)return -EINVAL;
    meta=gst_buffer_get_video_meta(buffer);if(!meta)return fail(p,-ENOTSUP,"missing VideoMeta");
    p->metadata_width=meta->width;p->metadata_height=meta->height;out->plane_count=meta->n_planes;
    out->pitch[0]=(uint32_t)meta->stride[0];out->pitch[1]=(uint32_t)meta->stride[1];
    out->offset[0]=meta->offset[0];out->offset[1]=meta->offset[1];
    if(meta->n_planes!=2u || meta->format!=GST_VIDEO_FORMAT_NV12 || meta->flags!=GST_VIDEO_FRAME_FLAG_NONE ||
       (meta->width!=1080u && meta->width!=1088u) || meta->height!=1920u ||
       meta->stride[0]!=1088 || meta->stride[1]!=1088)return fail(p,-ENOTSUP,"unsupported actual VideoMeta layout");
    crop=gst_buffer_get_video_crop_meta(buffer);
    out->crop_x=crop?crop->x:0;out->crop_y=crop?crop->y:0;
    out->crop_width=crop?crop->width:out->width;out->crop_height=crop?crop->height:out->height;
    out->memory_offset=offset;out->memory_bytes=bytes;
    for(unsigned i=0;i<2;++i){
        if(meta->offset[i]>UINT64_MAX-(uint64_t)offset)return -EOVERFLOW;
        out->offset[i]=(uint64_t)offset+meta->offset[i];out->pitch[i]=(uint32_t)meta->stride[i];
    }
    original=gst_dmabuf_memory_get_fd(memory);if(original<0)return -EINVAL;
    if(p->dmabuf_fd<0){p->dmabuf_fd=fcntl(original,F_DUPFD_CLOEXEC,3);if(p->dmabuf_fd<0)return -errno;}
    if(fstat(p->dmabuf_fd,&st) || fstat(original,&original_stat))return -errno;
    if(st.st_dev!=original_stat.st_dev || st.st_ino!=original_stat.st_ino)return -ESTALE;
    fdbytes=lseek(p->dmabuf_fd,0,SEEK_END);if(fdbytes<=0)return -EINVAL;
    if(lseek(p->dmabuf_fd,0,SEEK_SET)!=0)return -EIO;
    out->fd=p->dmabuf_fd;out->fd_bytes=(uint64_t)fdbytes;out->storage_device=(uint64_t)st.st_dev;out->storage_inode=st.st_ino;
    out->generation=1;out->dmabuf=1;out->producer_complete=1;out->lease_held=1;
    return ld_validate(out);
}
static int read_sync(void *user,int fd,uint64_t flags)
{struct dma_buf_sync sync={flags};(void)user;return ioctl(fd,DMA_BUF_IOCTL_SYNC,&sync)<0?-errno:0;}
static int start(struct vt_gst *stream)
{
    struct ld_gst *p=&stream->b;uint8_t *bytes=NULL;struct stat st,after;ssize_t n;gchar *sha=NULL;
    GstCaps *caps;GstAppSinkCallbacks callbacks={0};GstElementFactory *factory;
    gchar *video=NULL,*media=NULL;int e=-EIO;uint32_t covered=0;
    if(stream->started || stream->finished)return -EALREADY;
    stream->started=1;p->stage=1;
    p->input_fd=open(LS_INPUT_PATH,O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);if(p->input_fd<0)return -errno;
    if(fstat(p->input_fd,&st) || !S_ISREG(st.st_mode) || st.st_size!=(off_t)LS_INPUT_BYTES)return -EINVAL;
    bytes=g_malloc(LS_INPUT_BYTES);if(!bytes)return -ENOMEM;
    n=pread(p->input_fd,bytes,LS_INPUT_BYTES,0);if(n!=(ssize_t)LS_INPUT_BYTES)goto done;
    if(fstat(p->input_fd,&after) || st.st_dev!=after.st_dev || st.st_ino!=after.st_ino || st.st_size!=after.st_size ||
       st.st_mtim.tv_sec!=after.st_mtim.tv_sec || st.st_mtim.tv_nsec!=after.st_mtim.tv_nsec){e=-ESTALE;goto done;}
    sha=g_compute_checksum_for_data(G_CHECKSUM_SHA256,bytes,LS_INPUT_BYTES);if(!sha){e=-ENOMEM;goto done;}
    (void)snprintf(p->input_sha256,sizeof(p->input_sha256),"%s",sha);
    if(strcmp(sha,LS_INPUT_SHA256)){e=-EBADMSG;goto done;}
    p->stage=2;e=plugins(p);if(e)goto done;
    p->stage=3;p->pipeline=gst_pipeline_new("distinct-frame-producer");
    p->loose[0]=g_object_new(GST_TYPE_APP_SRC,"format",GST_FORMAT_TIME,"block",FALSE,NULL);
    p->loose[1]=gst_element_factory_make("h264parse",NULL);
    p->loose[2]=gst_element_factory_make("v4l2slh264dec",NULL);
    p->loose[3]=g_object_new(GST_TYPE_APP_SINK,"sync",FALSE,"max-buffers",1u,"drop",FALSE,
                            "wait-on-eos",FALSE,"enable-last-sample",FALSE,NULL);
    if(!p->pipeline || !p->loose[0] || !p->loose[1] || !p->loose[2] || !p->loose[3]){e=-ENODEV;goto done;}
    factory=gst_element_get_factory(p->loose[2]);
    if(!factory || !gst_plugin_feature_get_plugin_name(GST_PLUGIN_FEATURE(factory)) ||
       strcmp(gst_plugin_feature_get_plugin_name(GST_PLUGIN_FEATURE(factory)),"v4l2codecs") ||
       !g_object_class_find_property(G_OBJECT_GET_CLASS(p->loose[2]),"video-device")){e=-ENOTSUP;goto done;}
    g_object_get(p->loose[2],"video-device",&video,"media-device",&media,NULL);
    if(!video || strcmp(video,"/dev/video1")){e=-ENODEV;goto done;}
    if(media)(void)snprintf(p->media_path,sizeof(p->media_path),"%s",media);
    p->sink=p->loose[3];callbacks.propose_allocation=allocation;
    gst_app_sink_set_callbacks(GST_APP_SINK(p->sink),&callbacks,p,NULL);
    caps=gst_caps_from_string("video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12");
    gst_app_sink_set_caps(GST_APP_SINK(p->sink),caps);gst_caps_unref(caps);
    caps=gst_caps_from_string("video/x-h264,stream-format=byte-stream,alignment=au,framerate=60/1");
    gst_app_src_set_caps(GST_APP_SRC(p->loose[0]),caps);gst_caps_unref(caps);
    gst_app_src_set_max_bytes(GST_APP_SRC(p->loose[0]),LS_INPUT_BYTES);
    {GstElement *elements[4];memcpy(elements,p->loose,sizeof(elements));
     for(unsigned i=0;i<4;++i){if(!gst_bin_add(GST_BIN(p->pipeline),p->loose[i])){e=-EIO;goto done;}p->loose[i]=NULL;}
     if(!gst_element_link_many(elements[0],elements[1],elements[2],elements[3],NULL)){e=-ENOTSUP;goto done;}
     p->stage=4;if(gst_element_set_state(p->pipeline,GST_STATE_PLAYING)==GST_STATE_CHANGE_FAILURE){e=-EIO;goto done;}
     p->stage=5;
     for(unsigned check=0;check<LS_COUNT;++check){const struct ls_prediction *f=&ls_predictions[check];
      if(f->offset!=covered || !f->bytes || f->bytes>LS_INPUT_BYTES-covered){e=-EINVAL;goto done;}covered+=f->bytes;}
     if(covered!=LS_INPUT_BYTES){e=-EINVAL;goto done;}
     for(unsigned i=0;i<VC_COUNT;++i){const struct ls_prediction *f=&ls_predictions[i%LS_COUNT];GstBuffer *coded;
        coded=gst_buffer_new_allocate(NULL,f->bytes,NULL);if(!coded){e=-ENOMEM;goto done;}
        if(gst_buffer_fill(coded,0,bytes+f->offset,f->bytes)!=f->bytes){gst_buffer_unref(coded);e=-EIO;goto done;}
        GST_BUFFER_PTS(coded)=(uint64_t)i*1000000000u/60u;GST_BUFFER_DTS(coded)=GST_BUFFER_PTS(coded);
        GST_BUFFER_DURATION(coded)=(uint64_t)(i+1u)*1000000000u/60u-GST_BUFFER_PTS(coded);
        if(!i)GST_BUFFER_FLAG_SET(coded,GST_BUFFER_FLAG_DISCONT);
        if(gst_app_src_push_buffer(GST_APP_SRC(elements[0]),coded)!=GST_FLOW_OK){e=-EIO;goto done;}
        ++stream->pushed;
     }
     if(covered!=LS_INPUT_BYTES || gst_app_src_end_of_stream(GST_APP_SRC(elements[0]))!=GST_FLOW_OK){e=-EIO;goto done;}
    }
    p->stage=6;e=0;
done:
    g_free(bytes);g_free(sha);g_free(video);g_free(media);return e;
}
static int acquire(void *user,struct ld_source *out)
{
    struct vt_gst *stream=user;struct ld_gst *p=&stream->b;GstBuffer *buffer;GstState state;int e;
    if(stream->finished || stream->active || stream->expected_index>=VC_COUNT ||
       stream->pulled!=stream->expected_index || stream->released_samples!=stream->expected_index)return -EPROTO;
    if(!stream->started){e=start(stream);if(e)return e;}
    p->stage=7;p->sample=gst_app_sink_try_pull_sample(GST_APP_SINK(p->sink),0);
    if(!p->sample){GstBus *bus=gst_element_get_bus(p->pipeline);GstMessage *message=bus?gst_bus_pop_filtered(bus,GST_MESSAGE_ERROR):NULL;
        GError *error=NULL;gchar *debug=NULL;
        if(message){gst_message_parse_error(message,&error,&debug);e=fail(p,-EIO,error?error->message:"producer error");
            g_clear_error(&error);g_free(debug);gst_message_unref(message);}
        else e=gst_app_sink_is_eos(GST_APP_SINK(p->sink))?-ENODATA:-EAGAIN;
        if(bus)gst_object_unref(bus);
        return e;
    }
    stream->active=1;++stream->pulled;buffer=gst_sample_get_buffer(p->sample);
    if(!buffer)return -EINVAL;
    stream->last_pts=GST_BUFFER_PTS(buffer);stream->last_generation=(uint64_t)stream->expected_index+1u;
    if(stream->last_pts!=(uint64_t)stream->expected_index*1000000000u/60u)return fail(p,-EBADMSG,"unexpected source PTS/frame order");
    if(gst_element_get_state(p->pipeline,&state,NULL,stream->expected_index==0u?GST_SECOND:0)!=GST_STATE_CHANGE_SUCCESS ||
       state!=GST_STATE_PLAYING || !g_atomic_int_get(&p->allocation_queries))return -EPROTO;
    p->stage=8;e=describe(p,out);if(e)return e;p->description=*out;
    /* ONLY the two diagnostic endpoints map source storage on the CPU.
     * All other source leases stay hardware-only until the known GPU fence. */
    if(stream->expected_index==0u || stream->expected_index==VC_COUNT-1u){
    p->stage=9;p->mapping=mmap(NULL,(size_t)out->fd_bytes,PROT_READ,MAP_SHARED,p->dmabuf_fd,0);
    if(p->mapping==MAP_FAILED){p->mapping=NULL;return -errno;}
    if(!p->mapping){if(munmap(p->mapping,(size_t)out->fd_bytes))p->unmap_error=-errno;return -EFAULT;}
    }
    p->stage=10;return 0;
}
static int snapshot(void *user,const struct ld_source *s,uint8_t *out,size_t bytes)
{
    struct vt_gst *stream=user;struct ld_gst *p=&stream->b;struct ld_source current={0};
    const struct ld_read_ops ops={NULL,read_sync};struct ld_read_result result;gchar *sha;int e;
    if((stream->expected_index!=0u && stream->expected_index!=VC_COUNT-1u) || !stream->active || stream->finished || stream->expected_index>=VC_COUNT || !p->mapping ||
       !p->sample || stream->last_generation!=(uint64_t)stream->expected_index+1u ||
       GST_BUFFER_PTS(gst_sample_get_buffer(p->sample))!=(uint64_t)stream->expected_index*1000000000u/60u)return -ESTALE;
    e=describe(p,&current);if(e)return e;
    if(!ld_same_source(s,&current) || !ld_same_source(s,&p->description))return -ESTALE;
    e=ld_snapshot(s,p->mapping,(size_t)s->fd_bytes,out,bytes,&ops,&result);
    p->read_start+=result.starts;p->read_end+=result.ends;if(e){p->sync_error=e;return e;}
    ++p->readbacks;sha=g_compute_checksum_for_data(G_CHECKSUM_SHA256,out,bytes);if(!sha)return -ENOMEM;
    (void)snprintf(p->decoded_sha256,sizeof(p->decoded_sha256),"%s",sha);
    e=strcmp(sha,ls_predictions[stream->expected_index%LS_COUNT].source_sha)?-EBADMSG:0;g_free(sha);
    return e?fail(p,e,"decoded frame differs from frozen per-frame prediction"):0;
}
static int release(void *user)
{
    struct vt_gst *stream=user;struct ld_gst *p=&stream->b;int e=0;++stream->release_calls;
    /* Inner qualified transport calls this only pre-submit or KNOWN-complete.
     * It never reaches here on quarantine. Keep the decoder/pool alive. */
    if(p->mapping){void *map=p->mapping;p->mapping=NULL;
        if(munmap(map,(size_t)p->description.fd_bytes)){p->unmap_error=-errno;e=p->unmap_error;}}
    if(p->dmabuf_fd>=0){int fd=p->dmabuf_fd;p->dmabuf_fd=-1;if(close(fd) && !e)e=-errno;}
    if(p->sample){gst_sample_unref(p->sample);p->sample=NULL;++stream->released_samples;}
    stream->active=0;return e;
}
int vt_gst_expect(struct vt_gst *stream,uint32_t index)
{
    if(!stream || stream->finished || stream->active || index>=VC_COUNT ||
       stream->pulled!=index || stream->released_samples!=index)return -EPROTO;
    stream->expected_index=index;return 0;
}
int vt_gst_finish(struct vt_gst *stream,int require_eos)
{
    struct ld_gst *p=&stream->b;int e=0;
    if(stream->finished)return -EALREADY;
    if(stream->active)return -EBUSY; /* Never tear down an outstanding lease. */
    if(require_eos && p->pipeline){GstBus *bus=gst_element_get_bus(p->pipeline);
        GstMessage *message=bus?gst_bus_timed_pop_filtered(bus,GST_SECOND,GST_MESSAGE_EOS|GST_MESSAGE_ERROR):NULL;
        if(message && GST_MESSAGE_TYPE(message)==GST_MESSAGE_EOS)stream->eos=1;
        else e=-EIO;
        if(message)gst_message_unref(message);
        if(bus)gst_object_unref(bus);
    }
    if(p->pipeline && gst_element_set_state(p->pipeline,GST_STATE_NULL)!=GST_STATE_CHANGE_SUCCESS){
        p->stop_error=-EIO;return -EIO; /* retain graph/userdata until process exit */
    }
    if(p->pipeline){gst_object_unref(p->pipeline);p->pipeline=NULL;}
    for(unsigned i=0;i<4;++i)if(p->loose[i]){gst_object_unref(p->loose[i]);p->loose[i]=NULL;}
    if(p->input_fd>=0){int fd=p->input_fd;p->input_fd=-1;if(close(fd) && !e)e=-errno;}
    stream->finished=1;p->released=1;return e;
}
static int acquire_index(void *user,uint32_t index,struct ld_source *source,uint64_t *pts,uint64_t *generation)
{
 struct vt_gst *stream=user;int e=vt_gst_expect(stream,index);if(e)return e;
 e=acquire(stream,source);*pts=stream->last_pts;*generation=stream->last_generation;return e;
}
static int finish_adapter(void *user,int eos){return vt_gst_finish(user,eos);}
void vt_gst_init(struct vt_gst *stream,struct vc_producer *api)
{
    memset(stream,0,sizeof(*stream));stream->b.input_fd=-1;stream->b.dmabuf_fd=-1;stream->b.description.fd=-1;
    *api=(struct vc_producer){stream,acquire_index,snapshot,release,finish_adapter};
}
