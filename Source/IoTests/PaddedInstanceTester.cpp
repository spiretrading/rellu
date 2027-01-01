#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "XdTestPackage.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  constexpr auto SYMBOL_0 = std::string_view(R"(
{
 "type":"group",
 "name":"Outer",
 "id":"12345678-0000-4000-8000-000000000001",
 "transform":{
  "a":1,
  "b":0,
  "c":0,
  "d":1,
  "tx":16,
  "ty":1
 },
 "meta":{
  "ux":{
   "isContentAware":true,
   "hasContentBackground":true,
   "contentPadding":{
    "left":5,
    "right":5,
    "top":0,
    "bottom":0
   },
   "customConstraints":true,
   "constraintLeft":true,
   "constraintWidth":true,
   "constraintHeight":true,
   "symbolId":"12345678-0000-4000-8000-000000000002",
   "width":53,
   "height":18,
   "modTime":1643082085867,
   "stateId":"12345678-0000-4000-8000-000000000002"
  }
 },
 "group":{
  "children":[
   {
    "type":"shape",
    "name":"Background",
    "id":"12345678-0000-4000-8000-000000000003",
    "meta":{
     "ux":{
      "customConstraints":true,
      "constraintLeft":true,
      "constraintRight":true,
      "constraintTop":true,
      "constraintBottom":true
     }
    },
    "shape":{
     "type":"rect",
     "x":0,
     "y":0,
     "width":53,
     "height":18,
     "r":[
      2,
      2,
      2,
      2
     ]
    }
   },
   {
    "type":"group",
    "name":"Row",
    "id":"12345678-0000-4000-8000-000000000004",
    "transform":{
     "a":1,
     "b":0,
     "c":0,
     "d":1,
     "tx":-16,
     "ty":-1
    },
    "meta":{
     "ux":{
      "isContentAware":true,
      "contentStackType":"horizontal",
      "customConstraints":true,
      "constraintWidth":true,
      "constraintTop":true,
      "constraintBottom":true
     }
    },
    "group":{
     "children":[
      {
       "type":"group",
       "name":"Buttons",
       "id":"12345678-0000-4000-8000-000000000005",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":16,
        "ty":0
       },
       "meta":{
        "ux":{
         "isContentAware":true,
         "contentStackType":"vertical",
         "customConstraints":true,
         "constraintWidth":true,
         "constraintRight":true,
         "constraintHeight":true
        }
       },
       "group":{
        "children":[
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-000000000006",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":32,
           "ty":18
          },
          "meta":{
           "ux":{
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":16,
           "height":1
          }
         },
         {
          "type":"group",
          "name":"Button",
          "id":"12345678-0000-4000-8000-000000000007",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":30,
           "ty":1
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "customConstraints":true,
            "constraintWidth":true,
            "constraintRight":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "group":{
           "children":[
            {
             "type":"shape",
             "name":"Face",
             "id":"12345678-0000-4000-8000-000000000008",
             "transform":{
              "a":1,
              "b":0,
              "c":0,
              "d":1,
              "tx":2,
              "ty":1
             },
             "meta":{
              "ux":{
               "customConstraints":true,
               "constraintLeft":true,
               "constraintRight":true,
               "constraintTop":true,
               "constraintBottom":true
              }
             },
             "shape":{
              "type":"rect",
              "x":0,
              "y":0,
              "width":16,
              "height":16
             }
            },
            {
             "type":"group",
             "name":"Icon",
             "id":"12345678-0000-4000-8000-000000000009",
             "transform":{
              "a":1,
              "b":0,
              "c":0,
              "d":1,
              "tx":7,
              "ty":6
             },
             "meta":{
              "ux":{
               "customConstraints":true,
               "constraintWidth":true,
               "constraintHeight":true
              }
             },
             "group":{
              "children":[
               {
                "type":"shape",
                "name":"Line",
                "meta":{
                 "ux":{
                  "nameL10N":"SHAPE_LINE",
                  "customConstraints":true,
                  "constraintLeft":true,
                  "constraintRight":true,
                  "constraintTop":true,
                  "constraintBottom":true
                 }
                },
                "id":"12345678-0000-4000-8000-00000000000a",
                "shape":{
                 "type":"line",
                 "x1":0,
                 "y1":0,
                 "x2":6,
                 "y2":6
                }
               },
               {
                "type":"shape",
                "name":"Line",
                "meta":{
                 "ux":{
                  "nameL10N":"SHAPE_LINE",
                  "customConstraints":true,
                  "constraintLeft":true,
                  "constraintRight":true,
                  "constraintTop":true,
                  "constraintBottom":true
                 }
                },
                "id":"12345678-0000-4000-8000-00000000000b",
                "shape":{
                 "type":"line",
                 "x1":6,
                 "y1":0,
                 "x2":0,
                 "y2":6
                }
               }
              ]
             }
            }
           ]
          }
         },
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-00000000000c",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":32,
           "ty":1
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":16,
           "height":1
          }
         }
        ]
       }
      },
      {
       "type":"group",
       "name":"Labels",
       "id":"12345678-0000-4000-8000-00000000000d",
       "meta":{
        "ux":{
         "isContentAware":true,
         "contentStackType":"vertical",
         "contentStackMarginAfter":3,
         "customConstraints":true,
         "constraintLeft":true,
         "constraintWidth":true,
         "constraintHeight":true
        }
       },
       "group":{
        "children":[
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-00000000000e",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":21,
           "ty":17
          },
          "meta":{
           "ux":{
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":24,
           "height":2
          }
         },
         {
          "type":"text",
          "name":"Label",
          "id":"12345678-0000-4000-8000-00000000000f",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":21,
           "ty":14
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "singleTextObject":true,
            "rangedStyles":[
             {
              "length":0,
              "fontFamily":"Arial",
              "fontStyle":"Regular",
              "postscriptName":"ArialMT",
              "fontSize":12,
              "fill":{
               "value":4278190080
              }
             }
            ]
           }
          },
          "text":{
           "frame":{
            "type":"positioned"
           },
           "paragraphs":[
            {
             "lines":[
              [
               {
                "y":0,
                "from":0,
                "to":5,
                "x":0
               }
              ]
             ]
            }
           ],
           "rawText":"Label"
          }
         }
        ]
       }
      }
     ]
    }
   }
  ]
 }
}
)");

  constexpr auto INSTANCE_0 = std::string_view(R"(
{
 "type":"group",
 "name":"Outer",
 "id":"12345678-0000-4000-8000-000000000010",
 "transform":{
  "a":1,
  "b":0,
  "c":0,
  "d":1,
  "tx":-36,
  "ty":1
 },
 "meta":{
  "ux":{
   "isContentAware":true,
   "hasContentBackground":true,
   "contentPadding":{
    "left":5,
    "right":5,
    "top":0,
    "bottom":0
   },
   "contentStackMarginAfter":4,
   "symbolOverrides":{
    "propertyNames":[
     "transform",
     "width"
    ]
   },
   "customConstraints":true,
   "constraintLeft":true,
   "constraintWidth":true,
   "constraintHeight":true,
   "symbolId":"12345678-0000-4000-8000-000000000002",
   "width":82,
   "height":18,
   "syncMap":{
    "12345678-0000-4000-8000-000000000008":
     "12345678-0000-4000-8000-000000000011",
    "12345678-0000-4000-8000-000000000003":
     "12345678-0000-4000-8000-000000000012",
    "12345678-0000-4000-8000-000000000007":
     "12345678-0000-4000-8000-000000000013",
    "12345678-0000-4000-8000-000000000006":
     "12345678-0000-4000-8000-000000000014",
    "12345678-0000-4000-8000-00000000000f":
     "12345678-0000-4000-8000-000000000015",
    "12345678-0000-4000-8000-00000000000a":
     "12345678-0000-4000-8000-000000000016",
    "12345678-0000-4000-8000-000000000004":
     "12345678-0000-4000-8000-000000000017",
    "12345678-0000-4000-8000-000000000005":
     "12345678-0000-4000-8000-000000000018",
    "12345678-0000-4000-8000-00000000000d":
     "12345678-0000-4000-8000-000000000019",
    "12345678-0000-4000-8000-00000000000c":
     "12345678-0000-4000-8000-00000000001a",
    "12345678-0000-4000-8000-000000000009":
     "12345678-0000-4000-8000-00000000001b",
    "12345678-0000-4000-8000-00000000000e":
     "12345678-0000-4000-8000-00000000001c",
    "12345678-0000-4000-8000-00000000000b":
     "12345678-0000-4000-8000-00000000001d"
   },
   "stateId":"12345678-0000-4000-8000-000000000002",
   "symbolPaddingLeft":29
  }
 },
 "group":{
  "children":[
   {
    "type":"shape",
    "name":"Background",
    "id":"12345678-0000-4000-8000-000000000012",
    "meta":{
     "ux":{
      "symbolOverrides":{
       "propertyNames":[
        "bottomLeftCornerRadius",
        "bottomRightCornerRadius",
        "topLeftCornerRadius",
        "topRightCornerRadius"
       ]
      },
      "customConstraints":true,
      "constraintLeft":true,
      "constraintRight":true,
      "constraintTop":true,
      "constraintBottom":true
     }
    },
    "shape":{
     "type":"rect",
     "x":0,
     "y":0,
     "width":82,
     "height":18,
     "r":[
      3,
      3,
      3,
      3
     ]
    }
   },
   {
    "type":"group",
    "name":"Row",
    "id":"12345678-0000-4000-8000-000000000017",
    "transform":{
     "a":1,
     "b":0,
     "c":0,
     "d":1,
     "tx":13,
     "ty":-1
    },
    "meta":{
     "ux":{
      "isContentAware":true,
      "contentStackType":"horizontal",
      "customConstraints":true,
      "constraintWidth":true,
      "constraintTop":true,
      "constraintBottom":true
     }
    },
    "group":{
     "children":[
      {
       "type":"group",
       "name":"Buttons",
       "id":"12345678-0000-4000-8000-000000000018",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":16,
        "ty":0
       },
       "meta":{
        "ux":{
         "isContentAware":true,
         "contentStackType":"vertical",
         "customConstraints":true,
         "constraintWidth":true,
         "constraintRight":true,
         "constraintHeight":true
        }
       },
       "group":{
        "children":[
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-000000000014",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":32,
           "ty":18
          },
          "meta":{
           "ux":{
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":16,
           "height":1
          }
         },
         {
          "type":"group",
          "name":"Button",
          "id":"12345678-0000-4000-8000-000000000013",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":30,
           "ty":1
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "customConstraints":true,
            "constraintWidth":true,
            "constraintRight":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "group":{
           "children":[
            {
             "type":"shape",
             "name":"Face",
             "id":"12345678-0000-4000-8000-000000000011",
             "transform":{
              "a":1,
              "b":0,
              "c":0,
              "d":1,
              "tx":2,
              "ty":1
             },
             "meta":{
              "ux":{
               "customConstraints":true,
               "constraintLeft":true,
               "constraintRight":true,
               "constraintTop":true,
               "constraintBottom":true
              }
             },
             "shape":{
              "type":"rect",
              "x":0,
              "y":0,
              "width":16,
              "height":16
             }
            },
            {
             "type":"group",
             "name":"Icon",
             "id":"12345678-0000-4000-8000-00000000001b",
             "transform":{
              "a":1,
              "b":0,
              "c":0,
              "d":1,
              "tx":7,
              "ty":6
             },
             "meta":{
              "ux":{
               "customConstraints":true,
               "constraintWidth":true,
               "constraintHeight":true
              }
             },
             "group":{
              "children":[
               {
                "type":"shape",
                "name":"Line",
                "meta":{
                 "ux":{
                  "nameL10N":"SHAPE_LINE",
                  "customConstraints":true,
                  "constraintLeft":true,
                  "constraintRight":true,
                  "constraintTop":true,
                  "constraintBottom":true
                 }
                },
                "id":"12345678-0000-4000-8000-000000000016",
                "shape":{
                 "type":"line",
                 "x1":0,
                 "y1":0,
                 "x2":6,
                 "y2":6
                }
               },
               {
                "type":"shape",
                "name":"Line",
                "meta":{
                 "ux":{
                  "nameL10N":"SHAPE_LINE",
                  "customConstraints":true,
                  "constraintLeft":true,
                  "constraintRight":true,
                  "constraintTop":true,
                  "constraintBottom":true
                 }
                },
                "id":"12345678-0000-4000-8000-00000000001d",
                "shape":{
                 "type":"line",
                 "x1":6,
                 "y1":0,
                 "x2":0,
                 "y2":6
                }
               }
              ]
             }
            }
           ]
          }
         },
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-00000000001a",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":32,
           "ty":1
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":16,
           "height":1
          }
         }
        ]
       }
      },
      {
       "type":"group",
       "name":"Labels",
       "id":"12345678-0000-4000-8000-000000000019",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":-29,
        "ty":0
       },
       "meta":{
        "ux":{
         "isContentAware":true,
         "contentStackType":"vertical",
         "contentStackMarginAfter":3,
         "customConstraints":true,
         "constraintLeft":true,
         "constraintWidth":true,
         "constraintHeight":true
        }
       },
       "group":{
        "children":[
         {
          "type":"shape",
          "name":"Spacer",
          "id":"12345678-0000-4000-8000-00000000001c",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":21,
           "ty":17
          },
          "meta":{
           "ux":{
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "constraintHeight":true
           }
          },
          "shape":{
           "type":"rect",
           "x":0,
           "y":0,
           "width":24,
           "height":2
          }
         },
         {
          "type":"text",
          "name":"Label",
          "id":"12345678-0000-4000-8000-000000000015",
          "transform":{
           "a":1,
           "b":0,
           "c":0,
           "d":1,
           "tx":21,
           "ty":14
          },
          "meta":{
           "ux":{
            "contentStackMarginAfter":0,
            "symbolOverrides":{
             "propertyNames":[
              "text"
             ]
            },
            "customConstraints":true,
            "constraintWidth":true,
            "constraintTop":true,
            "singleTextObject":true,
            "rangedStyles":[
             {
              "length":0,
              "fontFamily":"Arial",
              "fontStyle":"Regular",
              "postscriptName":"ArialMT",
              "fontSize":12,
              "fill":{
               "value":4278190080
              }
             }
            ]
           }
          },
          "text":{
           "frame":{
            "type":"positioned"
           },
           "paragraphs":[
            {
             "lines":[
              [
               {
                "y":0,
                "from":0,
                "to":14,
                "x":0
               }
              ]
             ]
            }
           ],
           "rawText":"A longer label"
          }
         }
        ]
       }
      }
     ]
    }
   }
  ]
 }
}
)");

  constexpr auto MENU_SYMBOL = std::string_view(R"(
{
 "type":"group",
 "name":"Menu",
 "id":"12345678-0000-4000-8000-000000000200",
 "meta":{
  "ux":{
   "symbolId":"12345678-0000-4000-8000-000000000201",
   "width":200,
   "height":40,
   "stateId":"12345678-0000-4000-8000-000000000201",
   "states":[
    {
     "type":"group",
     "name":"Open",
     "id":"12345678-0000-4000-8000-000000000202",
     "meta":{
      "ux":{
       "symbolId":"12345678-0000-4000-8000-000000000201",
       "width":400,
       "height":320,
       "stateId":"12345678-0000-4000-8000-000000000202"
      }
     },
     "group":{
      "children":[
       {
        "type":"group",
        "name":"Picker",
        "id":"12345678-0000-4000-8000-000000000203",
        "transform":{
         "a":1,
         "b":0,
         "c":0,
         "d":1,
         "tx":-1000,
         "ty":-600
        },
        "meta":{
         "ux":{
          "isContentAware":true,
          "hasContentBackground":true,
          "contentPadding":{
           "left":20,
           "right":20,
           "top":20,
           "bottom":20
          },
          "contentStackType":"vertical"
         }
        },
        "group":{
         "children":[
          {
           "type":"shape",
           "name":"Plate",
           "id":"12345678-0000-4000-8000-000000000204",
           "transform":{
            "a":1,
            "b":0,
            "c":0,
            "d":1,
            "tx":1000,
            "ty":610
           },
           "meta":{
            "ux":{}
           },
           "shape":{
            "type":"rect",
            "x":0,
            "y":0,
            "width":400,
            "height":300
           }
          },
          {
           "type":"group",
           "name":"Palette",
           "id":"12345678-0000-4000-8000-000000000205",
           "meta":{
            "ux":{
             "isContentAware":true,
             "contentStackType":"horizontal"
            }
           },
           "group":{
            "children":[
             {
              "type":"group",
              "name":"Column",
              "id":"12345678-0000-4000-8000-000000000206",
              "transform":{
               "a":1,
               "b":0,
               "c":0,
               "d":1,
               "tx":100,
               "ty":20
              },
              "meta":{
               "ux":{
                "isContentAware":true,
                "contentStackType":"vertical"
               }
              },
              "group":{
               "children":[
                {
                 "type":"group",
                 "name":"Swatch",
                 "id":"12345678-0000-4000-8000-000000000207",
                 "transform":{
                  "a":1,
                  "b":0,
                  "c":0,
                  "d":1,
                  "tx":300,
                  "ty":80
                 },
                 "meta":{
                  "ux":{
                   "isContentAware":true,
                   "hasContentBackground":true,
                   "contentPadding":{
                    "left":5,
                    "right":5,
                    "top":5,
                    "bottom":5
                   }
                  }
                 },
                 "group":{
                  "children":[
                   {
                    "type":"shape",
                    "name":"Back",
                    "id":"12345678-0000-4000-8000-000000000208",
                    "transform":{
                     "a":1,
                     "b":0,
                     "c":0,
                     "d":1,
                     "tx":500,
                     "ty":600
                    },
                    "visible":false,
                    "shape":{
                     "type":"rect",
                     "x":0,
                     "y":0,
                     "width":40,
                     "height":30
                    }
                   },
                   {
                    "type":"group",
                    "name":"Face",
                    "id":"12345678-0000-4000-8000-000000000209",
                    "transform":{
                     "a":1,
                     "b":0,
                     "c":0,
                     "d":1,
                     "tx":0,
                     "ty":-20
                    },
                    "group":{
                     "children":[
                      {
                       "type":"shape",
                       "name":"Plate",
                       "id":"12345678-0000-4000-8000-00000000020a",
                       "transform":{
                        "a":1,
                        "b":0,
                        "c":0,
                        "d":1,
                        "tx":505,
                        "ty":625
                       },
                       "shape":{
                        "type":"rect",
                        "x":0,
                        "y":0,
                        "width":30,
                        "height":20
                       }
                      }
                     ]
                    }
                   }
                  ]
                 }
                }
               ]
              }
             }
            ]
           }
          }
         ]
        }
       }
      ]
     }
    }
   ]
  }
 },
 "group":{
  "children":[]
 }
}
)");

  constexpr auto MENU_INSTANCE = std::string_view(R"(
{
 "type":"group",
 "name":"Menu",
 "id":"12345678-0000-4000-8000-00000000020b",
 "transform":{
  "a":1,
  "b":0,
  "c":0,
  "d":1,
  "tx":100,
  "ty":50
 },
 "visible":false,
 "meta":{
  "ux":{
   "symbolId":"12345678-0000-4000-8000-000000000201",
   "width":400,
   "height":330,
   "syncMap":{
    "12345678-0000-4000-8000-000000000209":
     "12345678-0000-4000-8000-00000000020c",
    "12345678-0000-4000-8000-000000000206":
     "12345678-0000-4000-8000-00000000020d",
    "12345678-0000-4000-8000-000000000207":
     "12345678-0000-4000-8000-00000000020e",
    "12345678-0000-4000-8000-000000000208":
     "12345678-0000-4000-8000-00000000020f",
    "12345678-0000-4000-8000-00000000020a":
     "12345678-0000-4000-8000-000000000210",
    "12345678-0000-4000-8000-000000000205":
     "12345678-0000-4000-8000-000000000211",
    "12345678-0000-4000-8000-000000000203":
     "12345678-0000-4000-8000-000000000212"
   },
   "stateId":"12345678-0000-4000-8000-000000000202"
  }
 },
 "group":{
  "children":[
   {
    "type":"group",
    "name":"Picker",
    "id":"12345678-0000-4000-8000-000000000212",
    "transform":{
     "a":1,
     "b":0,
     "c":0,
     "d":1,
     "tx":0,
     "ty":-590
    },
    "meta":{
     "ux":{
      "isContentAware":true,
      "hasContentBackground":true,
      "contentPadding":{
       "left":20,
       "right":20,
       "top":20,
       "bottom":20
      },
      "contentStackType":"vertical"
     }
    },
    "group":{
     "children":[
      {
       "type":"syncRef",
       "syncSourceGuid":"12345678-0000-4000-8000-000000000205",
       "guid":"12345678-0000-4000-8000-000000000211",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":-1000,
        "ty":0
       },
       "group":{
        "children":[
         {
          "type":"syncRef",
          "syncSourceGuid":"12345678-0000-4000-8000-000000000206",
          "guid":"12345678-0000-4000-8000-00000000020d",
          "group":{
           "children":[
            {
             "type":"syncRef",
             "syncSourceGuid":"12345678-0000-4000-8000-000000000207",
             "guid":"12345678-0000-4000-8000-00000000020e",
             "transform":{
              "a":1,
              "b":0,
              "c":0,
              "d":1,
              "tx":800,
              "ty":80
             },
             "group":{
              "children":[
               {
                "type":"syncRef",
                "syncSourceGuid":"12345678-0000-4000-8000-000000000208",
                "guid":"12345678-0000-4000-8000-00000000020f",
                "transform":{
                 "a":1,
                 "b":0,
                 "c":0,
                 "d":1,
                 "tx":0,
                 "ty":600
                }
               },
               {
                "type":"syncRef",
                "syncSourceGuid":"12345678-0000-4000-8000-000000000209",
                "guid":"12345678-0000-4000-8000-00000000020c",
                "transform":{
                 "a":1,
                 "b":0,
                 "c":0,
                 "d":1,
                 "tx":5,
                 "ty":605
                },
                "group":{
                 "children":[
                  {
                   "type":"syncRef",
                   "syncSourceGuid":"12345678-0000-4000-8000-00000000020a",
                   "guid":"12345678-0000-4000-8000-000000000210",
                   "transform":{
                    "a":1,
                    "b":0,
                    "c":0,
                    "d":1,
                    "tx":0,
                    "ty":0
                   }
                  }
                 ]
                }
               }
              ]
             }
            }
           ]
          }
         }
        ]
       }
      }
     ]
    }
   }
  ]
 }
}
)");

  constexpr auto CARD_SYMBOL = std::string_view(R"(
{
 "type":"group",
 "name":"Card",
 "id":"12345678-0000-4000-8000-000000000300",
 "meta":{
  "ux":{
   "symbolId":"12345678-0000-4000-8000-000000000301",
   "width":110,
   "height":50,
   "stateId":"12345678-0000-4000-8000-000000000301"
  }
 },
 "group":{
  "children":[
   {
    "type":"group",
    "name":"Pill",
    "id":"12345678-0000-4000-8000-000000000302",
    "transform":{
     "a":1,
     "b":0,
     "c":0,
     "d":1,
     "tx":8,
     "ty":2
    },
    "meta":{
     "ux":{
      "isContentAware":true,
      "hasContentBackground":true,
      "contentPadding":{
       "left":20,
       "right":20,
       "top":8,
       "bottom":8
      }
     }
    },
    "group":{
     "children":[
      {
       "type":"shape",
       "name":"Box",
       "id":"12345678-0000-4000-8000-000000000303",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":2,
        "ty":8
       },
       "shape":{
        "type":"rect",
        "x":0,
        "y":0,
        "width":100,
        "height":40
       }
      },
      {
       "type":"shape",
       "name":"Label",
       "id":"12345678-0000-4000-8000-000000000304",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":22,
        "ty":16
       },
       "shape":{
        "type":"rect",
        "x":0,
        "y":0,
        "width":60,
        "height":24
       }
      }
     ]
    }
   }
  ]
 }
}
)");

  constexpr auto CARD_INSTANCE = std::string_view(R"(
{
 "type":"group",
 "name":"Card",
 "id":"12345678-0000-4000-8000-000000000305",
 "transform":{
  "a":1,
  "b":0,
  "c":0,
  "d":1,
  "tx":500,
  "ty":0
 },
 "meta":{
  "ux":{
   "symbolId":"12345678-0000-4000-8000-000000000301",
   "width":110,
   "height":50,
   "syncMap":{
    "12345678-0000-4000-8000-000000000302":
     "12345678-0000-4000-8000-000000000306",
    "12345678-0000-4000-8000-000000000303":
     "12345678-0000-4000-8000-000000000307",
    "12345678-0000-4000-8000-000000000304":
     "12345678-0000-4000-8000-000000000308"
   },
   "stateId":"12345678-0000-4000-8000-000000000301"
  }
 },
 "group":{
  "children":[
   {
    "type":"syncRef",
    "syncSourceGuid":"12345678-0000-4000-8000-000000000302",
    "guid":"12345678-0000-4000-8000-000000000306",
    "transform":{
     "a":1,
     "b":0,
     "c":0,
     "d":1,
     "tx":10,
     "ty":10
    },
    "group":{
     "children":[
      {
       "type":"shape",
       "name":"Box",
       "id":"12345678-0000-4000-8000-000000000307",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":0,
        "ty":0
       },
       "shape":{
        "type":"rect",
        "x":0,
        "y":0,
        "width":100,
        "height":40
       }
      },
      {
       "type":"syncRef",
       "syncSourceGuid":"12345678-0000-4000-8000-000000000304",
       "guid":"12345678-0000-4000-8000-000000000308",
       "transform":{
        "a":1,
        "b":0,
        "c":0,
        "d":1,
        "tx":20,
        "ty":8
       }
      }
     ]
    }
   }
  ]
 }
}
)");

  std::string join(std::initializer_list<std::string_view> parts) {
    auto text = std::string();
    for(auto& part : parts) {
      text += part;
    }
    return text;
  }

  NodeId find_named(const Document& document, const NodeId& root,
      const std::vector<std::string>& names) {
    auto current = root;
    for(auto& name : names) {
      auto next = NodeId();
      for(auto& child : document.get(current).m_children) {
        auto& node = document.get(child);
        auto resolution = node.get_reference() ?
          resolve_reference(document.get_nodes(), child) : std::nullopt;
        auto& shown = resolution ? document.get(resolution->m_source) : node;
        if(shown.m_header.m_name == name) {
          next = child;
        }
      }
      if(next.is_nil()) {
        return next;
      }
      current = next;
    }
    return current;
  }

  std::string replace(std::string text, std::string_view from,
      std::string_view to) {
    auto position = text.find(from);
    REQUIRE(position != std::string::npos);
    text.replace(position, from.size(), to);
    return text;
  }

  struct Card {
    Document m_document;
    std::optional<History> m_history;
    NodeId m_main;
    NodeId m_background;
    NodeId m_content;

    explicit Card(const std::string& instance) {
      auto package = XdTestPackage();
      auto symbols = QJsonArray();
      symbols.append(parse_json(CARD_SYMBOL));
      package.m_resources.insert("symbols", symbols);
      package.m_pasteboard.append(parse_json(instance));
      import_package(package, m_document);
      m_history.emplace(m_document);
      auto component =
        m_document.get_resources().m_components.begin()->first;
      auto command = m_history->execute(
        std::make_unique<RestoreMainComponentCommand>(
          component, make_translation(-900, -900), estimate_text_bounds));
      m_main = static_cast<const RestoreMainComponentCommand&>(
        *command).get_main();
      m_history->seal();
      m_background = *parse_node_id("12345678-0000-4000-8000-000000000307");
      m_content = *parse_node_id("12345678-0000-4000-8000-000000000308");
      REQUIRE(!m_document.get(m_background).get_reference());
    }

    void move(const std::string& name, Point delta) {
      auto id = find_named(m_document, m_main, {"Pill", name});
      REQUIRE(!id.is_nil());
      m_history->execute(
        std::make_unique<TranslateCommand>(std::vector{id}, delta));
    }

    Rect get_bounds(const NodeId& id) const {
      return *get_world_bounds(m_document, id);
    }

    const Margins& get_padding() const {
      auto pill = m_document.get(m_background).m_parent;
      auto resolution = m_document.get(pill).get_reference() ?
        resolve_reference(m_document.get_nodes(), pill) : std::nullopt;
      auto& rendered =
        resolution ? m_document.get(resolution->m_source) :
          m_document.get(pill);
      return rendered.get_group()->m_padding->m_padding;
    }
  };
}

TEST_SUITE("PaddedInstances") {
  TEST_CASE("moved_background_in_resized_copy") {
    auto package = XdTestPackage();
    auto symbols = QJsonArray();
    symbols.append(parse_json(join({SYMBOL_0})));
    package.m_resources.insert("symbols", symbols);
    package.m_pasteboard.append(
      parse_json(join({INSTANCE_0})));
    auto document = Document();
    import_package(package, document);
    auto history = History(document);
    auto component = ComponentId();
    for(auto& entry : document.get_resources().m_components) {
      component = entry.first;
    }
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(500, 0), estimate_text_bounds));
    auto main = static_cast<const RestoreMainComponentCommand&>(
      *command).get_main();
    auto instance = *parse_node_id(
      "12345678-0000-4000-8000-000000000010");
    auto content = document.get(instance).m_children[1];
    auto before = *get_world_bounds(document, content);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(main).m_children.front()}, Point(7, 3)));
    auto after = *get_world_bounds(document, content);
    REQUIRE(after.m_x == doctest::Approx(before.m_x));
    REQUIRE(after.m_y == doctest::Approx(before.m_y));
  }

  TEST_CASE("moved_background_in_offset_copy_of_state") {
    auto package = XdTestPackage();
    auto symbols = QJsonArray();
    symbols.append(parse_json(MENU_SYMBOL));
    package.m_resources.insert("symbols", symbols);
    package.m_pasteboard.append(parse_json(MENU_INSTANCE));
    auto document = Document();
    import_package(package, document);
    auto history = History(document);
    auto component = document.get_resources().m_components.begin()->first;
    auto command = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(-900, -900), estimate_text_bounds));
    auto main = static_cast<const RestoreMainComponentCommand&>(
      *command).get_main();
    auto& states = document.get_resources().m_components.at(component).
      m_states;
    REQUIRE(states.size() == 1);
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId(states.front().m_id)));
    history.seal();
    auto box = find_named(document, main,
      {"Picker", "Palette", "Column", "Swatch", "Back"});
    REQUIRE(!box.is_nil());
    auto face = find_named(document, main,
      {"Picker", "Palette", "Column", "Swatch", "Face"});
    REQUIRE(!face.is_nil());
    auto copy = *parse_node_id("12345678-0000-4000-8000-00000000020e");
    REQUIRE(document.get(copy).m_children.size() == 2);
    auto background = document.get(copy).m_children.front();
    auto content = document.get(copy).m_children.back();
    auto before = *get_world_bounds(document, box);
    auto origin = *get_world_bounds(document, face);
    auto offset = *get_world_bounds(document, background);
    auto start = *get_world_bounds(document, content);
    history.execute(make_instance_edit(document, std::vector{box},
      std::make_unique<TranslateCommand>(std::vector{box}, Point(7, 3))));
    history.seal();
    auto after = *get_world_bounds(document, box);
    auto arranged = *get_world_bounds(document, face);
    REQUIRE(after.m_x - arranged.m_x ==
      doctest::Approx(before.m_x - origin.m_x + 7));
    REQUIRE(after.m_y - arranged.m_y ==
      doctest::Approx(before.m_y - origin.m_y + 3));
    auto placed = *get_world_bounds(document, background);
    auto shown = *get_world_bounds(document, content);
    REQUIRE(placed.m_x - shown.m_x ==
      doctest::Approx(offset.m_x - start.m_x + 7));
    REQUIRE(placed.m_y - shown.m_y ==
      doctest::Approx(offset.m_y - start.m_y + 3));
    auto& node = document.get(copy);
    auto resolution = node.get_reference() ?
      resolve_reference(document.get_nodes(), copy) : std::nullopt;
    auto& rendered = resolution ? document.get(resolution->m_source) : node;
    auto& padding = rendered.get_group()->m_padding->m_padding;
    REQUIRE(shown.m_x - padding.m_left == doctest::Approx(placed.m_x));
    REQUIRE(shown.m_y - padding.m_top == doctest::Approx(placed.m_y));
  }

  TEST_CASE("moved_content_beside_own_background_in_offset_copy") {
    auto card = Card(std::string(CARD_INSTANCE));
    auto before = card.get_bounds(card.m_content);
    card.move("Label", Point(7, 3));
    auto shown = card.get_bounds(card.m_content);
    auto placed = card.get_bounds(card.m_background);
    REQUIRE(shown.m_x == doctest::Approx(before.m_x + 7));
    REQUIRE(shown.m_x - placed.m_x == doctest::Approx(20));
    REQUIRE(shown.m_y - placed.m_y == doctest::Approx(8));
  }

  TEST_CASE("moved_own_background_in_offset_copy") {
    auto card = Card(std::string(CARD_INSTANCE));
    auto before = card.get_bounds(card.m_background);
    auto content = card.get_bounds(card.m_content);
    card.move("Box", Point(7, 3));
    auto placed = card.get_bounds(card.m_background);
    REQUIRE(placed.m_x == doctest::Approx(before.m_x + 7));
    REQUIRE(placed.m_y == doctest::Approx(before.m_y + 3));
    REQUIRE(card.get_bounds(card.m_content).m_x ==
      doctest::Approx(content.m_x));
    auto& padding = card.get_padding();
    REQUIRE(padding.m_left == doctest::Approx(content.m_x - placed.m_x));
    REQUIRE(padding.m_top == doctest::Approx(content.m_y - placed.m_y));
  }

  TEST_CASE("moved_content_beside_own_background_in_overridden_copy") {
    auto card = Card(replace(std::string(CARD_INSTANCE),
      "\"guid\":\"12345678-0000-4000-8000-000000000308\",",
      "\"guid\":\"12345678-0000-4000-8000-000000000308\",\"meta\":{\"ux\":{"
      "\"symbolOverrides\":{\"propertyNames\":[\"transform\"]}}},"));
    auto content = card.get_bounds(card.m_content);
    auto before = card.get_bounds(card.m_background);
    card.move("Label", Point(7, 3));
    REQUIRE(card.get_bounds(card.m_content).m_x ==
      doctest::Approx(content.m_x));
    auto placed = card.get_bounds(card.m_background);
    REQUIRE(placed.m_x == doctest::Approx(before.m_x));
    REQUIRE(placed.m_y == doctest::Approx(before.m_y));
  }

  TEST_CASE("moved_content_beside_own_background_in_padded_copy") {
    auto instance = replace(std::string(CARD_INSTANCE),
      "\"type\":\"syncRef\",\n"
      "    \"syncSourceGuid\":\"12345678-0000-4000-8000-000000000302\",\n"
      "    \"guid\":\"12345678-0000-4000-8000-000000000306\",",
      "\"type\":\"group\",\"name\":\"Pill\","
      "\"id\":\"12345678-0000-4000-8000-000000000306\",\"meta\":{\"ux\":{"
      "\"isContentAware\":true,\"hasContentBackground\":true,"
      "\"contentPadding\":{\"left\":30,\"right\":20,\"top\":8,"
      "\"bottom\":8},\"symbolOverrides\":{\"propertyNames\":["
      "\"contentPadding\"]}}},");
    instance = replace(instance, "\"tx\":20,", "\"tx\":30,");
    auto card = Card(instance);
    REQUIRE(card.get_padding().m_left == doctest::Approx(30));
    auto before = card.get_bounds(card.m_content);
    card.move("Label", Point(7, 3));
    auto shown = card.get_bounds(card.m_content);
    auto placed = card.get_bounds(card.m_background);
    REQUIRE(shown.m_x == doctest::Approx(before.m_x + 7));
    REQUIRE(card.get_padding().m_left == doctest::Approx(30));
    REQUIRE(shown.m_x - placed.m_x == doctest::Approx(30));
    REQUIRE(shown.m_y - placed.m_y == doctest::Approx(8));
  }
}
