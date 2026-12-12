/* A real GStreamer output for Aster's AC'97 PCM queue. Negotiation upstream
 * does channel mixing and rate conversion; the base sink supplies the clock. */
#define _GNU_SOURCE
#define PACKAGE "aster-audio"
#include <gst/base/gstbasesink.h>
#include <unistd.h>
#include "../api.h"
typedef struct {
    GstBaseSink base;
} AsterSink;
typedef struct {
    GstBaseSinkClass base;
} AsterSinkClass;
G_DEFINE_TYPE(AsterSink, aster_sink, GST_TYPE_BASE_SINK)
static GstStaticPadTemplate pad = GST_STATIC_PAD_TEMPLATE(
    "sink", GST_PAD_SINK, GST_PAD_ALWAYS,
    GST_STATIC_CAPS(
        "audio/x-raw, format=(string)S16LE, channels=(int)2, rate=(int)48000, layout=(string)interleaved"));
static GstFlowReturn render(GstBaseSink *sink, GstBuffer *buffer) {
    GstMapInfo map;
    if (!gst_buffer_map(buffer, &map, GST_MAP_READ))
        return GST_FLOW_ERROR;
    long rc = syscall(AS_AUDIO, map.data, map.size);
    gst_buffer_unmap(buffer, &map);
    return rc < 0 ? GST_FLOW_ERROR : GST_FLOW_OK;
}
static gboolean start(GstBaseSink *sink) {
    Info hw = {0};
    return !syscall(AS_QUERY, &hw, sizeof hw, ASTER_INFO_VERSION) && hw.pcm;
}
static void aster_sink_class_init(AsterSinkClass *c) {
    GstElementClass *e = GST_ELEMENT_CLASS(c);
    gst_element_class_set_static_metadata(e, "Aster stereo output", "Sink/Audio", "Aster native PCM device",
                                          "Aster");
    gst_element_class_add_static_pad_template(e, &pad);
    GST_BASE_SINK_CLASS(c)->start = start;
    GST_BASE_SINK_CLASS(c)->render = render;
}
static void aster_sink_init(AsterSink *c) {
    gst_base_sink_set_sync(GST_BASE_SINK(c), TRUE);
}
static gboolean plugin(GstPlugin *p) {
    return gst_element_register(p, "astersink", GST_RANK_PRIMARY + 100, aster_sink_get_type());
}
GST_PLUGIN_DEFINE(GST_VERSION_MAJOR, GST_VERSION_MINOR, astersink, "Aster AC97", plugin, "1.0", "LGPL",
                  "Aster", "https://gstreamer.freedesktop.org/")
