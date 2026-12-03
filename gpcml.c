//Interface to Alan Murta's General Polygon Clipper Library
#include "gpc.h"
#include <stdio.h>
#include <caml/alloc.h>
#include <caml/memory.h>
#include <caml/mlvalues.h>
#include <caml/custom.h>
#include <assert.h>
#include <limits.h>
#include <caml/signals.h>

#include <stdlib.h>
#include <caml/fail.h>

static void freepolygon(value);

//Free a (possibly partially built) gpc polygon, including the structure itself
static void free_gpc_polygon(gpc_polygon *p) {
  if (p) {
    gpc_free_polygon(p);
    free(p);
  }
}

//Called by OCaml's garbage collector when a polygon needs freeing
void freepolygon(value poly) {
  free_gpc_polygon(*(gpc_polygon **) Data_custom_val(poly));
}

//The structure for the custom operations for our custom block which will hold a gpc polygon pointer
static struct custom_operations polygon_ops = {"Poly/v0.1",
                                        freepolygon,
                                        custom_compare_default,
                                        custom_hash_default,
                                        custom_serialize_default,
                                        custom_deserialize_default
                                       };

//Approximate C heap memory used by a gpc polygon, so the GC can account for it
static mlsize_t polygon_size(gpc_polygon *p) {
  mlsize_t size = sizeof(gpc_polygon);
  int x;
  size += (mlsize_t) p->num_contours * (sizeof(gpc_vertex_list) + sizeof(int));
  for(x = 0; x < p->num_contours; x++)
    size += (mlsize_t) p->contour[x].num_vertices * sizeof(gpc_vertex);
  return size;
}

//Wrap a gpc polygon in a custom block, to be freed by the GC
static value wrap_polygon(gpc_polygon *p) {
  CAMLparam0();
  CAMLlocal1(cst);
  cst = caml_alloc_custom_mem(&polygon_ops, sizeof(gpc_polygon*), polygon_size(p));
  *((gpc_polygon **) Data_custom_val(cst)) = p;
  CAMLreturn(cst);
}

//Build a gpc polygon from an OCaml one. The count fields must agree with the
//lengths of the arrays, or Invalid_argument is raised.
CAMLprim value gpcml_buildpolygon (value mlpoly) {
  CAMLparam1 (mlpoly);
  value holes = Field(mlpoly, 1);
  value contours = Field(mlpoly, 2);
  long num_contours = Long_val(Field(mlpoly, 0));
  gpc_polygon *p;
  int x, y;
  if (num_contours < 0 || num_contours > INT_MAX
      || (mlsize_t) num_contours != Wosize_val(holes)
      || (mlsize_t) num_contours != Wosize_val(contours))
    caml_invalid_argument("Clip: number of contours does not match array lengths");
  for(x = 0; x < num_contours; x++) {
    value contour = Field(contours, x);
    long num_vertices = Long_val(Field(contour, 0));
    if (num_vertices < 0 || num_vertices > INT_MAX
        || (mlsize_t) num_vertices != Wosize_val(Field(contour, 1)))
      caml_invalid_argument("Clip: number of vertices does not match array length");
  }
  /* No OCaml allocation happens from here until wrap_polygon, so the values
     above remain valid. */
  p = (gpc_polygon *) malloc(sizeof(gpc_polygon));
  if (!p) caml_raise_out_of_memory();
  p->num_contours = (int) num_contours;
  p->hole = NULL;
  p->contour = NULL;
  if (num_contours > 0) {
    p->hole = (int *) malloc(sizeof(int) * num_contours);
    p->contour = (gpc_vertex_list *) calloc(num_contours, sizeof(gpc_vertex_list));
    if (!p->hole || !p->contour) {
      free(p->hole); free(p->contour); free(p);
      caml_raise_out_of_memory();
    }
  }
  for(x = 0; x < num_contours; x++) {
    value contour = Field(contours, x);
    value vertices = Field(contour, 1);
    int num_vertices = (int) Long_val(Field(contour, 0));
    p->hole[x] = Int_val(Field(holes, x));
    p->contour[x].num_vertices = num_vertices;
    p->contour[x].vertex = NULL;
    if (num_vertices > 0) {
      p->contour[x].vertex = (gpc_vertex *) malloc(sizeof(gpc_vertex) * num_vertices);
      if (!p->contour[x].vertex) {
        free_gpc_polygon(p);
        caml_raise_out_of_memory();
      }
    }
    for(y = 0; y < num_vertices; y++) {
      p->contour[x].vertex[y].x = Double_field(Field(vertices, y), 0);
      p->contour[x].vertex[y].y = Double_field(Field(vertices, y), 1);
    }
  }
  CAMLreturn(wrap_polygon(p));
}

//Build an OCaml polygon from a gpc one
CAMLprim value gpcml_getpolygon(value poly) {
  CAMLparam1(poly);
  CAMLlocal1(mlp);
  CAMLlocal5(holes, contours, contour, vertices, vertex);
  int x, y;
  gpc_polygon *p = *(gpc_polygon **) Data_custom_val(poly);
  mlp = caml_alloc_tuple(3);
  Store_field(mlp, 0, Val_int(p->num_contours));
  if (p->num_contours == 0)
  {
    holes = Atom(0);
    contours = Atom(0);
  }
  else
  {
    holes = caml_alloc(p->num_contours, 0);
    contours = caml_alloc(p->num_contours, 0);
    for(x = 0; x < p->num_contours; x++) {
      Store_field(holes, x, Val_int(p->hole[x]));
      contour = caml_alloc_tuple(2);
      Store_field(contour, 0, Val_int(p->contour[x].num_vertices));
      if (p->contour[x].num_vertices == 0) 
      {
        vertices = Atom(0);
        Store_field(contour, 1, vertices);
      }
      else
      {
        vertices = caml_alloc(p->contour[x].num_vertices, 0);
        Store_field(contour, 1, vertices);
        for(y = 0; y < p->contour[x].num_vertices; y++) {
          vertex = caml_alloc(2 * Double_wosize, Double_array_tag);
          Store_double_field(vertex, 0, (p->contour[x].vertex)[y].x);
          Store_double_field(vertex, 1, (p->contour[x].vertex)[y].y);
          Store_field(vertices, y, vertex);
        }
      }
      Store_field(contours, x, contour);
    }
  }
  Store_field(mlp, 1, holes);
  Store_field(mlp, 2, contours);
  CAMLreturn(mlp);
}

//Print a polygon to standard output
CAMLprim value gpcml_printpolygon (value valpolygon) {
  CAMLparam1 (valpolygon);
  gpc_polygon* p = *(gpc_polygon**) Data_custom_val(valpolygon);
  int x, y;
  printf("\nContours: %i\n", p->num_contours);
  for(x = 0; x < p->num_contours; x++) {
    printf("  Contour %i has %i vertices and hole %i:\n", x, p->contour[x].num_vertices, p->hole[x]);
    for(y = 0; y < p->contour[x].num_vertices; y++) {
      printf("    Vertex %i: (x = %f, y = %f)\n", y, (p->contour[x].vertex)[y].x, (p->contour[x].vertex)[y].y);
    }
  }
  fflush(stdout);
  CAMLreturn(Val_unit);
}

//Clip one polygon against another, returning the result
CAMLprim value gpcml_clip(value p, value q, value op) {
 CAMLparam3(p, q, op);
 gpc_polygon *rp;
 gpc_op gpc_clipop;
 gpc_polygon *real_p;
 gpc_polygon *real_q;
 assert(Is_block(p) && Tag_val(p) == Custom_tag);
 assert(Is_block(q) && Tag_val(q) == Custom_tag);
 real_p = *(gpc_polygon**) Data_custom_val(p);
 real_q = *(gpc_polygon**) Data_custom_val(q);
 switch (Int_val(op)) {
   case 0: gpc_clipop = GPC_DIFF; break;
   case 1: gpc_clipop = GPC_INT; break;
   case 2: gpc_clipop = GPC_XOR; break;
   case 3: gpc_clipop = GPC_UNION; break;
   default: caml_invalid_argument("Clip: unknown clip operation");
 }
 rp = (gpc_polygon *) malloc(sizeof(gpc_polygon));
 if (!rp) caml_raise_out_of_memory();

 caml_enter_blocking_section();
 gpc_polygon_clip(gpc_clipop, real_p, real_q, rp);
 caml_leave_blocking_section();

 CAMLreturn(wrap_polygon(rp));
}
