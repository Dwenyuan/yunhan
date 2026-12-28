#pragma once

#include <ibus.h>

G_BEGIN_DECLS

#define YUNHAN_TYPE_ENGINE (yunhan_engine_get_type())
#define YUNHAN_ENGINE(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST((obj), YUNHAN_TYPE_ENGINE, YunhanEngine))
#define YUNHAN_IS_ENGINE(obj) (G_TYPE_CHECK_INSTANCE_TYPE((obj), YUNHAN_TYPE_ENGINE))
#define YUNHAN_ENGINE_CLASS(klass) \
  (G_TYPE_CHECK_CLASS_CAST((klass), YUNHAN_TYPE_ENGINE, YunhanEngineClass))

typedef struct _YunhanEngine YunhanEngine;
typedef struct _YunhanEngineClass YunhanEngineClass;

GType yunhan_engine_get_type(void);

struct _YunhanEngine {
  IBusEngine parent_instance;
  gpointer impl;  // C++ 实现（YunhanEngineImpl*）
};

struct _YunhanEngineClass {
  IBusEngineClass parent_class;
};

G_END_DECLS
