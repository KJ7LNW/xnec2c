/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU Library General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 *  The official website and doumentation for xnec2c is available here:
 *    https://www.xnec2c.org/
 */

/******* Translated to the C language by N. Kyriazis  20 Aug 2003 ******

  Program NEC(input,tape5=input,output,tape11,tape12,tape13,tape14,
  tape15,tape16,tape20,tape21)

  Numerical Electromagnetics Code (NEC2)  developed at Lawrence
  Livermore lab., Livermore, CA.  (contact G. Burke at 415-422-8414
  for problems with the NEC code. For problems with the vax implem-
  entation, contact J. Breakall at 415-422-8196 or E. Domning at 415
  422-5936)
  file created 4/11/80.

 ***********Notice**********
 This computer code material was prepared as an account of work
 sponsored by the United States government.  Neither the United
 States nor the United States Department Of Energy, nor any of
 their employees, nor any of their contractors, subcontractors,
 or their employees, makes any warranty, express or implied, or
 assumes any legal liability or responsibility for the accuracy,
 completeness or usefulness of any information, apparatus, product
 or process disclosed, or represents that its use would not infringe
 privately-owned rights.

 ***********************************************************************/

#include "matrix.h"
#include "shared.h"
#include "mathlib.h"

// Smallest pivot magnitude expected of a structure matrix's factors
#define PIVOT_MAG_MIN 1.0e-5

/*-------------------------------------------------------------------*/

/* cmss computes matrix elements for surface-surface interactions. */
  static void
cmss( int j1, int j2, int im1, int im2,
    complex double *cmx, int nrow, int itrp )
{
  int i1, i2, icomp, ii1, i, il, ii2, jj1, j, jl, jj2;
  double t1xi, t1yi, t1zi, t2xi, t2yi, t2zi, xi, yi, zi;
  complex double g11, g12, g21, g22;

  i1=( im1+1)/2;
  i2=( im2+1)/2;
  icomp= i1*2-3;
  ii1=-2;
  if( icomp+2 < im1)
    ii1=-3;

  /* loop over observation patches */
  il = -1;
  for( i = i1; i <= i2; i++ )
  {
    il++;
    icomp += 2;
    ii1 += 2;
    ii2 = ii1+1;

    t1xi= data.patches[il].t1x * data.patches[il].psalp;
    t1yi= data.patches[il].t1y * data.patches[il].psalp;
    t1zi= data.patches[il].t1z * data.patches[il].psalp;
    t2xi= data.patches[il].t2x * data.patches[il].psalp;
    t2yi= data.patches[il].t2y * data.patches[il].psalp;
    t2zi= data.patches[il].t2z * data.patches[il].psalp;
    xi= data.patches[il].px;
    yi= data.patches[il].py;
    zi= data.patches[il].pz;

    /* loop over source patches */
    jj1=-2;
    for( j = j1; j <= j2; j++ )
    {
      jl=j-1;
      jj1 += 2;
      jj2 = jj1+1;

      dataj.s= data.patches[jl].pbi;
      dataj.isrc= jl;
      dataj.xj= data.patches[jl].px;
      dataj.yj= data.patches[jl].py;
      dataj.zj= data.patches[jl].pz;
      dataj.t1xj= data.patches[jl].t1x;
      dataj.t1yj= data.patches[jl].t1y;
      dataj.t1zj= data.patches[jl].t1z;
      dataj.t2xj= data.patches[jl].t2x;
      dataj.t2yj= data.patches[jl].t2y;
      dataj.t2zj= data.patches[jl].t2z;

      hintg( xi, yi, zi);

      g11=-( t2xi* dataj.exk+ t2yi* dataj.eyk+ t2zi* dataj.ezk);
      g12=-( t2xi* dataj.exs+ t2yi* dataj.eys+ t2zi* dataj.ezs);
      g21=-( t1xi* dataj.exk+ t1yi* dataj.eyk+ t1zi* dataj.ezk);
      g22=-( t1xi* dataj.exs+ t1yi* dataj.eys+ t1zi* dataj.ezs);

      if( i == j )
      {
        g11 -= .5;
        g22 += .5;
      }

      /* normal fill */
      if( itrp == 0)
      {
        if( icomp >= im1 )
        {
          cmx[ii1+jj1*nrow]= g11;
          cmx[ii1+jj2*nrow]= g12;
        }

        if( icomp >= im2 )
          continue;

        cmx[ii2+jj1*nrow]= g21;
        cmx[ii2+jj2*nrow]= g22;
        continue;

      } /* if( itrp == 0) */

      /* transposed fill */
      if( icomp >= im1 )
      {
        cmx[jj1+ii1*nrow]= g11;
        cmx[jj2+ii1*nrow]= g12;
      }

      if( icomp >= im2 )
        continue;

      cmx[jj1+ii2*nrow]= g21;
      cmx[jj2+ii2*nrow]= g22;

    } /* for( j = j1; j <= j2; j++ ) */

  } /* for( i = i1; i <= i2; i++ ) */

  return;
}

/*-----------------------------------------------------------------------*/

/* cmws computes matrix elements for wire-surface interactions */
  static void
cmws( int j, int i1, int i2, complex double *cmx,
    int nr, complex double *cw, int itrp )
{
  int ipr, i, ipatch, ik, js=0, ij, jx;
  double xi, yi, zi, tx, ty, tz;
  complex double etk, ets, etc;

  j--;
  dataj.s= data.segments[j].si;
  dataj.isrc= j;
  dataj.b= data.segments[j].bi;
  dataj.xj= data.segments[j].x;
  dataj.yj= data.segments[j].y;
  dataj.zj= data.segments[j].z;
  dataj.cabj= data.segments[j].cab;
  dataj.sabj= data.segments[j].sab;
  dataj.salpj= data.segments[j].salp;

  /* observation loop */
  ipr= -1;
  for( i = i1; i <= i2; i++ )
  {
    ipr++;
    ipatch=(i+1)/2;
    ik= i-( i/2)*2;

    if( (ik != 0) || (ipr == 0) )
    {
      js= ipatch-1;
      xi= data.patches[js].px;
      yi= data.patches[js].py;
      zi= data.patches[js].pz;
      hsfld( xi, yi, zi, 0.0);

      if( ik != 0 )
      {
        tx= data.patches[js].t2x;
        ty= data.patches[js].t2y;
        tz= data.patches[js].t2z;
      }
      else
      {
        tx= data.patches[js].t1x;
        ty= data.patches[js].t1y;
        tz= data.patches[js].t1z;
      }

    } /* if( (ik != 0) || (ipr == 0) ) */
    else
    {
      tx= data.patches[js].t1x;
      ty= data.patches[js].t1y;
      tz= data.patches[js].t1z;

    } /* if( (ik != 0) || (ipr == 0) ) */

    etk=-( dataj.exk* tx+ dataj.eyk* ty +
        dataj.ezk* tz)* data.patches[js].psalp;
    ets=-( dataj.exs* tx+ dataj.eys* ty +
        dataj.ezs* tz)* data.patches[js].psalp;
    etc=-( dataj.exc* tx+ dataj.eyc* ty +
        dataj.ezc* tz)* data.patches[js].psalp;

    /* fill matrix elements.  element locations */
    /* determined by connection data. */

    /* normal fill */
    if( itrp == 0)
    {
      for( ij = 0; ij < segj.jsno; ij++ )
      {
        jx= segj.jco[ij]-1;
        cmx[ipr+jx*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }

      continue;
    } /* if( itrp == 0) */

    /* transposed fill */
    if( itrp != 2)
    {
      for( ij = 0; ij < segj.jsno; ij++ )
      {
        jx= segj.jco[ij]-1;
        cmx[jx+ipr*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }

      continue;
    } /* if( itrp != 2) */

    /* transposed fill - c(ws) and d(ws)prime (=cw) */
    for( ij = 0; ij < segj.jsno; ij++ )
    {
      jx= segj.jco[ij]-1;
      if( jx < nr)
        cmx[jx+ipr*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      else
      {
        jx -= nr;
        cw[jx+ipr*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }
    } /* for( ij = 0; ij < segj.jsno; ij++ ) */

  } /* for( i = i1; i <= i2; i++ ) */

  return;
}

/*-----------------------------------------------------------------------*/

/* cmww computes matrix elements for wire-wire interactions */
  static void
cmww( int j, int i1, int i2, complex double *cmx,
    int nr, complex double *cw, int nw, int itrp)
{
  int ipr, iprx, i, ij, jx;
  double xi, yi, zi, ai, cabi, sabi, salpi;
  complex double etk, ets, etc;

  /* set source segment parameters */
  jx = j;
  j--;
  dataj.s= data.segments[j].si;
  dataj.isrc= j;
  dataj.b= data.segments[j].bi;
  dataj.xj= data.segments[j].x;
  dataj.yj= data.segments[j].y;
  dataj.zj= data.segments[j].z;
  dataj.cabj= data.segments[j].cab;
  dataj.sabj= data.segments[j].sab;
  dataj.salpj= data.segments[j].salp;

  /* decide whether ext. t.w. approx. can be used */
  if( dataj.iexk != 0)
  {
    ipr = data.segments[j].icon1;
    if (ipr > PCHCON) dataj.ind1 = 0;
    else if( ipr < 0 )
    {
      ipr= -ipr;
      iprx= ipr-1;

      if( -data.segments[iprx].icon1 != jx )
        dataj.ind1=2;
      else
      {
        xi= fabs( dataj.cabj* data.segments[iprx].cab + dataj.sabj*
                 data.segments[iprx].sab + dataj.salpj* data.segments[iprx].salp);
        if( (xi < 0.999999) ||
            (fabs(data.segments[iprx].bi/dataj.b-1.0) > 1.0e-6) )
          dataj.ind1=2;
        else
          dataj.ind1=0;

      } /* if( -data.segments[iprx].icon1 != jx ) */

    } /* if( ipr < 0 ) */
    else
    {
      iprx = ipr-1;
      if( ipr == 0 )
        dataj.ind1=1;
      else
      {
        if( ipr != jx )
        {
          if(data.segments[iprx].icon2 != jx )
            dataj.ind1=2;
          else
          {
            xi= fabs( dataj.cabj* data.segments[iprx].cab + dataj.sabj*
                     data.segments[iprx].sab + dataj.salpj* data.segments[iprx].salp);
            if( (xi < 0.999999) ||
                (fabs(data.segments[iprx].bi/dataj.b-1.0) > 1.0e-6) )
              dataj.ind1=2;
            else
              dataj.ind1=0;

          } /* if( data.segments[iprx].icon2 != jx ) */

        } /* if( ipr != jx ) */
        else if( (dataj.cabj* dataj.cabj +
              dataj.sabj* dataj.sabj) > 1.0e-8)
          dataj.ind1=2;
        else
          dataj.ind1=0;

      } /* if( ipr == 0 ) */

    } /* if( ipr < 0 ) */

    ipr = data.segments[j].icon2;
    if (ipr > PCHCON) dataj.ind2 = 2;
    else if( ipr < 0 )
    {
      ipr= -ipr;
      iprx = ipr-1;
      if( -data.segments[iprx].icon2 != jx )
        dataj.ind2=2;
      else
      {
        xi= fabs( dataj.cabj* data.segments[iprx].cab + dataj.sabj*
                 data.segments[iprx].sab + dataj.salpj* data.segments[iprx].salp);
        if( (xi < 0.99999) ||
            (fabs(data.segments[iprx].bi/dataj.b-1.0) > 1.0e-6) )
          dataj.ind2=2;
        else
          dataj.ind2=0;

      } /* if( -data.segments[iprx].icon2 != jx ) */

    } /* if( ipr < 0 ) */
    else
    {
      iprx = ipr-1;
      if( ipr == 0 )
        dataj.ind2=1;
      else
      {
        if( ipr != jx )
        {
          if(data.segments[iprx].icon1 != jx )
            dataj.ind2=2;
          else
          {
            xi= fabs( dataj.cabj* data.segments[iprx].cab + dataj.sabj*
                     data.segments[iprx].sab + dataj.salpj* data.segments[iprx].salp);
            if( (xi < 0.999999) ||
                (fabs(data.segments[iprx].bi/dataj.b-1.0) > 1.0e-6) )
              dataj.ind2=2;
            else
              dataj.ind2=0;

          } /* if( data.segments[iprx].icon1 != jx ) */

        } /* if( ipr != jx ) */
        else if( (dataj.cabj* dataj.cabj +
              dataj.sabj* dataj.sabj) > 1.0e-8)
          dataj.ind2=2;
        else
          dataj.ind2=0;

      } /* if( ipr == 0 ) */

    } /* if( ipr < 0 ) */

  } /* if( dataj.iexk != 0) */

  /* observation loop */
  ipr=-1;
  for( i = i1-1; i < i2; i++ )
  {
    ipr++;
    ij= i-j;
    xi= data.segments[i].x;
    yi= data.segments[i].y;
    zi= data.segments[i].z;
    ai= data.segments[i].bi;
    cabi= data.segments[i].cab;
    sabi= data.segments[i].sab;
    salpi= data.segments[i].salp;

    efld( xi, yi, zi, ai, ij);

    etk= dataj.exk* cabi+ dataj.eyk *
      sabi+ dataj.ezk* salpi;
    ets= dataj.exs* cabi+ dataj.eys *
      sabi+ dataj.ezs* salpi;
    etc= dataj.exc* cabi+ dataj.eyc *
      sabi+ dataj.ezc* salpi;

    /* fill matrix elements. element locations */
    /* determined by connection data. */

    /* normal fill */
    if( itrp == 0)
    {
      for( ij = 0; ij < segj.jsno; ij++ )
      {
        jx = segj.jco[ij]-1;
        cmx[ipr+jx*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }
      continue;
    }

    /* transposed fill */
    if( itrp != 2)
    {
      for( ij = 0; ij < segj.jsno; ij++ )
      {
        jx= segj.jco[ij]-1;
        cmx[jx+ipr*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }
      continue;
    }

    /* trans. fill for c(ww) - test for elements for d(ww)prime */
    for( ij = 0; ij < segj.jsno; ij++ )
    {
      jx= segj.jco[ij]-1;
      if( jx < nr)
        cmx[jx+ipr*nr] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      else
      {
        jx -= nr;
        cw[jx*ipr*nw] += etk* segj.ax[ij] +
          ets* segj.bx[ij]+ etc* segj.cx[ij];
      }

    } /* for( ij = 0; ij < segj.jsno; ij++ ) */

  } /* for( i = i1-1; i < i2; i++ ) */

  return;
}

/*-----------------------------------------------------------------------*/

/* cmset sets up the complex structure matrix in the array cm */
  void
cmset( int nrow, complex double *cmx, double rkhx, int iexkx )
{
  int mp2, neq, npeq, it, i, j, i1, i2, in2, im1;
  int im2, ist, ij, ipr, jss, jm1, jm2, jst, k, ka, kk;
  complex double zaj, deter, *scm = NULL;

  mp2=2* data.mp;
  npeq= data.np+ mp2;
  neq= data.n+2* data.m;
  smat.nop = neq/npeq;

  dataj.rkh= rkhx;
  dataj.iexk= iexkx;
  it= matpar.nlast;

  for( i = 0; i < nrow; i++ )
    for( j = 0; j < it; j++ )
      cmx[i+j*nrow]= CPLX_00;

  i1= 1;
  i2= it;
  in2= i2;

  if( in2 > data.np)
    in2= data.np;

  im1= i1- data.np;
  im2= i2- data.np;

  if( im1 < 1)
    im1=1;

  ist=1;
  if( i1 <= data.np)
    ist= data.np- i1+2;

  /* wire source loop */
  if( data.n != 0)
  {
    for( j = 1; j <= data.n; j++ )
    {
      trio(j);
      for( i = 0; i < segj.jsno; i++ )
      {
        ij= segj.jco[i];
        segj.jco[i]=(( ij-1)/ data.np)* mp2+ ij;
      }

      if( i1 <= in2)
        cmww( j, i1, in2, cmx, nrow, cmx, nrow,1);

      if( im1 <= im2)
        cmws( j, im1, im2, &cmx[(ist-1)*nrow], nrow, cmx, 1);

      /* matrix elements modified by loading */
      if( zload.nload == 0)
        continue;

      if( j > data.np)
        continue;

      ipr= j;
      if( (ipr < 1) || (ipr > it) )
        continue;

      zaj= zload.zarray[j-1];

      for( i = 0; i < segj.jsno; i++ )
      {
        jss= segj.jco[i];
        cmx[(jss-1)+(ipr-1)*nrow] -=
          ( segj.ax[i]+ segj.cx[i])* zaj;
      }

    } /* for( j = 1; j <= n; j++ ) */

  } /* if( n != 0) */

  if( data.m != 0)
  {
    /* matrix elements for patch current sources */
    jm1=1- data.mp;
    jm2=0;
    jst=1- mp2;

    for( i = 0; i < smat.nop; i++ )
    {
      jm1 += data.mp;
      jm2 += data.mp;
      jst += npeq;

      if( i1 <= in2)
        cmsw( jm1, jm2, i1, in2,
            &cmx[(jst-1)], cmx, 0, nrow, 1);

      if( im1 <= im2)
        cmss( jm1, jm2, im1, im2,
            &cmx[(jst-1)+(ist-1)*nrow], nrow, 1);
    }

  } /* if( m != 0) */

  if( matpar.icase == 1)
    return;
  mem_array_alloc(&scm, data.np2m);

  /* combine elements for symmetry modes */
  for( i = 0; i < it; i++ )
  {
    for( j = 0; j < npeq; j++ )
    {
      for( k = 0; k < smat.nop; k++ )
      {
        ka= j+ k*npeq;
        scm[k]= cmx[ka+i*nrow];
      }

      deter= scm[0];

      for( kk = 1; kk < smat.nop; kk++ )
        deter += scm[kk];

      cmx[j+i*nrow]= deter;

      for( k = 1; k < smat.nop; k++ )
      {
        ka= j+ k*npeq;
        deter= scm[0];

        for( kk = 1; kk < smat.nop; kk++ )
        {
          deter += scm[kk]* smat.ssx[k+kk*smat.nop];
          cmx[ka+i*nrow]= deter;
        }

      } /* for( k = 1; k < smat.nop; k++ ) */

    } /* for( j = 0; j < npeq; j++ ) */

  } /* for( i = 0; i < it; i++ ) */

  mem_array_free(&scm);

  return;
}

/*-----------------------------------------------------------------------*/

/* Patch-current matrix-element scratch, reused across cmsw() calls. */
static complex double *emel = NULL;

/**
 * matrix_data_free() - Release persistent matrix storage and the math library
 */
  void
matrix_data_free( void )
{
  mem_array_free( &cm );
  mem_array_free( &emel );

  /* Close the library the solver bound, now that computation has stopped. */
  mathlib_shutdown();

} /* matrix_data_free() */

/*-----------------------------------------------------------------------*/

/* computes matrix elements for e along wires due to patch current */
  void
cmsw( int j1, int j2, int i1, int i2, complex double *cmx,
    complex double *cw, int ncw, int nrow, int itrp )
{
  int jsnox; /* -1 offset to "jsno" for array indexing */
  mem_array_alloc(&emel, 9);

  jsnox = segj.jsno-1;

  if( itrp >= 0)
  {
    int k, icgo, i, ipch, jl, j, js, il, ip;
    double xi, yi, zi, cabi, sabi, salpi, fsign=1.0, pyl, pxl;

    k=-1;
    icgo=0;

    /* observation loop */
    for( i = i1-1; i < i2; i++ )
    {
      k++;
      xi= data.segments[i].x;
      yi= data.segments[i].y;
      zi= data.segments[i].z;
      cabi= data.segments[i].cab;
      sabi= data.segments[i].sab;
      salpi= data.segments[i].salp;
      ipch=0;

      if(data.segments[i].icon1 >= PCHCON)
      {
        ipch= data.segments[i].icon1-PCHCON;
        fsign=-1.0;
      }

      if(data.segments[i].icon2 >= PCHCON)
      {
        ipch= data.segments[i].icon2-PCHCON;
        fsign=1.0;
      }

      /* source loop */
      jl = -1;
      for( j = j1; j <= j2; j++ )
      {
        jl += 2;
        js = j-1;
        dataj.t1xj= data.patches[js].t1x;
        dataj.t1yj= data.patches[js].t1y;
        dataj.t1zj= data.patches[js].t1z;
        dataj.t2xj= data.patches[js].t2x;
        dataj.t2yj= data.patches[js].t2y;
        dataj.t2zj= data.patches[js].t2z;
        dataj.xj= data.patches[js].px;
        dataj.yj= data.patches[js].py;
        dataj.zj= data.patches[js].pz;
        dataj.s= data.patches[js].pbi;
        dataj.isrc= js;

        /* ground loop */
        for( ip = 1; ip <= gnd.ksymp; ip++ )
        {
          dataj.ipgnd= ip;

          if( ((ipch == j) || (icgo != 0)) && (ip != 2) )
          {
            if( icgo <= 0 )
            {
              pcint( xi, yi, zi, cabi, sabi, salpi, emel);

              pyl= M_PI* data.segments[i].si * fsign;
              pxl= sin( pyl);
              pyl= cos( pyl);
              dataj.exc= emel[8]* fsign;

              trio(i+1);

              il= i-ncw;
              if( i < data.np)
                il += (il/data.np)*2*data.mp;

              if( itrp == 0 )
                cw[k+il*nrow] +=
                  dataj.exc*( segj.ax[jsnox] +
                      segj.bx[jsnox]* pxl+ segj.cx[jsnox]* pyl);
              else
                cw[il+k*nrow] +=
                  dataj.exc*( segj.ax[jsnox] +
                      segj.bx[jsnox]* pxl+ segj.cx[jsnox]* pyl);

            } /* if( icgo <= 0 ) */

            if( itrp == 0)
            {
              cmx[k+(jl-1)*nrow]= emel[icgo];
              cmx[k+jl*nrow]    = emel[icgo+4];
            }
            else
            {
              cmx[(jl-1)+k*nrow]= emel[icgo];
              cmx[jl+k*nrow]    = emel[icgo+4];
            }

            icgo++;
            if( icgo == 4)
              icgo=0;

            continue;

          } /* if( ((ipch == (j+1)) || (icgo != 0)) && (ip != 2) ) */

          unere( xi, yi, zi);

          /* normal fill */
          if( itrp == 0)
          {
            cmx[k+(jl-1)*nrow] +=
              dataj.exk* cabi+ dataj.eyk* sabi+ dataj.ezk* salpi;
            cmx[k+jl*nrow]     +=
              dataj.exs* cabi+ dataj.eys* sabi+ dataj.ezs* salpi;
            continue;
          }

          /* transposed fill */
          cmx[(jl-1)+k*nrow] +=
            dataj.exk* cabi+ dataj.eyk* sabi+ dataj.ezk* salpi;
          cmx[jl+k*nrow]     +=
            dataj.exs* cabi+ dataj.eys* sabi+ dataj.ezs* salpi;

        } /* for( ip = 1; ip <= gnd.ksymp; ip++ ) */

      } /* for( j = j1; j <= j2; j++ ) */

    } /* for( i = i1-1; i < i2; i++ ) */

  } /* if( itrp >= 0) */

  return;
}

/*-----------------------------------------------------------------------*/

/* etmns fills the array e with the negative of the */
/* electric field incident on the structure. e is the */
/* right hand side of the matrix equation. */
  void
etmns( double p1, double p2, double p3, double p4,
    double p5, double p6, int ipr, complex double *e )
{
  int i, is, i1=0, i2=0, neq;
  double cth, sth, cph, sph, cet, set, pxl, pyl, pzl, wx;
  double wy, wz, qx, qy, qz, arg, ds, dsh, rs, r;
  complex double cx, cy, cz, er, et, ezh;
  complex double erh, rrv=CPLX_00, rrh=CPLX_00, tt1, tt2;

  neq= data.n+2*data.m;
  vsorc.nqds=0;

  /* applied field of voltage sources for transmitting case */
  if( (ipr == 0) || (ipr == 5) )
  {
    for( i = 0; i < neq; i++ )
      e[i]=CPLX_00;

    if( vsorc.nsant != 0)
    {
      for( i = 0; i < vsorc.nsant; i++ )
      {
        is= vsorc.isant[i]-1;
        e[is]= -vsorc.vsant[i]/(data.segments[is].si * data.wlam);
      }
    }

    if( vsorc.nvqd == 0)
      return;

    for( i = 0; i < vsorc.nvqd; i++ )
    {
      is= vsorc.ivqd[i];
      qdsrc( is, vsorc.vqd[i], e);
    }
    return;

  } /* if( (ipr <= 0) || (ipr == 5) ) */

  /* incident plane wave, linearly polarized. */
  if( ipr <= 3)
  {
    cth= cos( p1);
    sth= sin( p1);
    cph= cos( p2);
    sph= sin( p2);
    cet= cos( p3);
    set= sin( p3);
    pxl= cth* cph* cet- sph* set;
    pyl= cth* sph* cet+ cph* set;
    pzl= -sth* cet;
    wx= -sth* cph;
    wy= -sth* sph;
    wz= -cth;
    qx= wy* pzl- wz* pyl;
    qy= wz* pxl- wx* pzl;
    qz= wx* pyl- wy* pxl;

    if( gnd.ksymp != 1)
    {
      if( gnd.iperf != 1)
      {
        rrv= csqrt(1.0- gnd.zrati* gnd.zrati* sth* sth);
        rrh= gnd.zrati* cth;
        rrh=( rrh- rrv)/( rrh+ rrv);
        rrv= gnd.zrati* rrv;
        rrv=-( cth- rrv)/( cth+ rrv);
      }
      else
      {
        rrv=-CPLX_10;
        rrh=-CPLX_10;
      } /* if( gnd.iperf != 1) */

    } /* if( gnd.ksymp != 1) */

    if( ipr <= 1)
    {
      if( data.n != 0)
      {
        for( i = 0; i < data.n; i++ )
        {
          arg= -M_2PI*( wx* data.segments[i].x + wy* data.segments[i].y + wz* data.segments[i].z);
          e[i]=-( pxl* data.segments[i].cab + pyl* data.segments[i].sab + pzl*
                 data.segments[i].salp)* cmplx( cos( arg), sin( arg));
        }

        if( gnd.ksymp != 1)
        {
          tt1=( pyl* cph- pxl* sph)*( rrh- rrv);
          cx= rrv* pxl- tt1* sph;
          cy= rrv* pyl+ tt1* cph;
          cz= -rrv* pzl;

          for( i = 0; i < data.n; i++ )
          {
            arg= -M_2PI*( wx* data.segments[i].x + wy* data.segments[i].y - wz* data.segments[i].z);
            e[i]= e[i]-( cx* data.segments[i].cab + cy* data.segments[i].sab +
                        cz* data.segments[i].salp)* cmplx(cos( arg), sin( arg));
          }

        } /* if( gnd.ksymp != 1) */

      } /* if( data.n != 0) */

      if( data.m == 0)
        return;

      i= -1;
      i1= data.n-2;
      for( is = 0; is < data.m; is++ )
      {
        i++;
        i1 += 2;
        i2 = i1+1;
        arg= -M_2PI*( wx* data.patches[i].px +
                     wy* data.patches[i].py + wz* data.patches[i].pz);
        tt1= cmplx( cos( arg), sin( arg)) *
          data.patches[i].psalp * RETA;
        e[i2]=( qx* data.patches[i].t1x + qy* data.patches[i].t1y +
               qz* data.patches[i].t1z)* tt1;
        e[i1]=( qx* data.patches[i].t2x + qy* data.patches[i].t2y +
               qz* data.patches[i].t2z)* tt1;
      }

      if( gnd.ksymp == 1)
        return;

      tt1=( qy* cph- qx* sph)*( rrv- rrh);
      cx=-( rrh* qx- tt1* sph);
      cy=-( rrh* qy+ tt1* cph);
      cz= rrh* qz;

      i= -1;
      i1= data.n-2;
      for( is = 0; is < data.m; is++ )
      {
        i++;
        i1 += 2;
        i2 = i1+1;
        arg= -M_2PI*( wx* data.patches[i].px +
                     wy* data.patches[i].py - wz* data.patches[i].pz);
        tt1= cmplx( cos( arg), sin( arg)) *
          data.patches[i].psalp * RETA;
        e[i2]= e[i2]+( cx* data.patches[i].t1x + cy *
                      data.patches[i].t1y + cz* data.patches[i].t1z)* tt1;
        e[i1]= e[i1]+( cx* data.patches[i].t2x + cy *
                      data.patches[i].t2y + cz* data.patches[i].t2z)* tt1;
      }
      return;

    } /* if( ipr <= 1) */

    /* incident plane wave, elliptic polarization. */
    tt1=-(CPLX_01)* p6;
    if( ipr == 3)
      tt1= -tt1;

    if( data.n != 0)
    {
      cx= pxl+ tt1* qx;
      cy= pyl+ tt1* qy;
      cz= pzl+ tt1* qz;

      for( i = 0; i < data.n; i++ )
      {
        arg= -M_2PI*( wx* data.segments[i].x + wy* data.segments[i].y + wz* data.segments[i].z);
        e[i]=-( cx* data.segments[i].cab + cy* data.segments[i].sab +
               cz * data.segments[i].salp)* cmplx( cos( arg), sin( arg));
      }

      if( gnd.ksymp != 1)
      {
        tt2=( cy* cph- cx* sph)*( rrh- rrv);
        cx= rrv* cx- tt2* sph;
        cy= rrv* cy+ tt2* cph;
        cz= -rrv* cz;

        for( i = 0; i < data.n; i++ )
        {
          arg= -M_2PI*( wx* data.segments[i].x + wy* data.segments[i].y - wz* data.segments[i].z);
          e[i]= e[i]-( cx* data.segments[i].cab + cy* data.segments[i].sab +
                      cz* data.segments[i].salp)* cmplx(cos( arg), sin( arg));
        }

      } /* if( gnd.ksymp != 1) */

    } /* if( n != 0) */

    if( data.m == 0)
      return;

    cx= qx- tt1* pxl;
    cy= qy- tt1* pyl;
    cz= qz- tt1* pzl;

    i= -1;
    i1= data.n-2;
    for( is = 0; is < data.m; is++ )
    {
      i++;
      i1 += 2;
      i2 = i1+1;
      arg= -M_2PI*( wx* data.patches[i].px +
                   wy* data.patches[i].py + wz* data.patches[i].pz);
      tt2= cmplx( cos( arg),
          sin( arg)) * data.patches[i].psalp * RETA;
      e[i2]=( cx* data.patches[i].t1x +
             cy* data.patches[i].t1y + cz* data.patches[i].t1z)* tt2;
      e[i1]=( cx* data.patches[i].t2x +
             cy* data.patches[i].t2y + cz* data.patches[i].t2z)* tt2;
    }

    if( gnd.ksymp == 1)
      return;

    tt1=( cy* cph- cx* sph)*( rrv- rrh);
    cx=-( rrh* cx- tt1* sph);
    cy=-( rrh* cy+ tt1* cph);
    cz= rrh* cz;

    i= -1;
    i1= data.n-2;
    for( is=0; is < data.m; is++ )
    {
      i++;
      i1 += 2;
      i2 = i1+1;
      arg= -M_2PI*( wx* data.patches[i].px +
                   wy* data.patches[i].py - wz* data.patches[i].pz);
      tt1= cmplx( cos( arg), sin( arg)) *
        data.patches[i].psalp * RETA;
      e[i2]= e[i2]+( cx* data.patches[i].t1x + cy *
                    data.patches[i].t1y + cz* data.patches[i].t1z)* tt1;
      e[i1]= e[i1]+( cx* data.patches[i].t2x + cy *
                    data.patches[i].t2y + cz* data.patches[i].t2z)* tt1;
    }

    return;

  } /* if( ipr <= 3) */

  /* incident field of an elementary current source. */
  wz= cos( p4);
  wx= wz* cos( p5);
  wy= wz* sin( p5);
  wz= sin( p4);
  ds= p6*59.9580;
  dsh= p6/(2.0* M_2PI);

  for( i = 0; i < data.npm; i++ )
  {
    /* patch index, valid only when i >= data.n */
    int pi = i - data.n;

    if( i >= data.n )
    {
      i1 = data.n + 2*pi;
      i2 = i1+1;
      pxl= data.patches[pi].px - p1;
      pyl= data.patches[pi].py - p2;
      pzl= data.patches[pi].pz - p3;
    }
    else
    {
      pxl= data.segments[i].x - p1;
      pyl= data.segments[i].y - p2;
      pzl= data.segments[i].z - p3;
    }

    rs= pxl* pxl+ pyl* pyl+ pzl* pzl;
    if( rs < 1.0e-30)
    {
      /* Zero the coincident element: the source supplies no field at
       * its own point and the solver reads every right hand side row.
       */
      if( i < data.n )
        e[i]= CPLX_00;
      else
      {
        e[i1]= CPLX_00;
        e[i2]= CPLX_00;
      }

      continue;
    }

    r= sqrt( rs);
    pxl= pxl/ r;
    pyl= pyl/ r;
    pzl= pzl/ r;
    cth= pxl* wx+ pyl* wy+ pzl* wz;
    sth= sqrt(1.0- cth* cth);
    qx= pxl- wx* cth;
    qy= pyl- wy* cth;
    qz= pzl- wz* cth;

    arg= sqrt( qx* qx+ qy* qy+ qz* qz);
    if( arg >= 1.0e-30)
    {
      qx= qx/ arg;
      qy= qy/ arg;
      qz= qz/ arg;
    }
    else
    {
      qx=1.0;
      qy=0.0;
      qz=0.0;

    } /* if( arg >= 1.0e-30) */

    arg= -M_2PI* r;
    tt1= cmplx( cos( arg), sin( arg));

    if( i < data.n )
    {
      tt2= cmplx(1.0,-1.0/( r* M_2PI))/ rs;
      er= ds* tt1* tt2* cth;
      et=.5* ds* tt1*((CPLX_01)* M_2PI/ r+ tt2)* sth;
      ezh= er* cth- et* sth;
      erh= er* sth+ et* cth;
      cx= ezh* wx+ erh* qx;
      cy= ezh* wy+ erh* qy;
      cz= ezh* wz+ erh* qz;
      e[i]=-( cx* data.segments[i].cab +
             cy* data.segments[i].sab + cz* data.segments[i].salp);
    }
    else
    {
      pxl= wy* qz- wz* qy;
      pyl= wz* qx- wx* qz;
      pzl= wx* qy- wy* qx;
      tt2= dsh* tt1* cmplx(1.0/ r, M_2PI) /
        r* sth* data.patches[pi].psalp;
      cx= tt2* pxl;
      cy= tt2* pyl;
      cz= tt2* pzl;
      e[i2]= cx* data.patches[pi].t1x +
        cy* data.patches[pi].t1y + cz* data.patches[pi].t1z;
      e[i1]= cx* data.patches[pi].t2x +
        cy* data.patches[pi].t2y + cz* data.patches[pi].t2z;
    } /* if( i < data.n) */

  } /* for( i = 0; i < npm; i++ ) */

  return;
}

/*-----------------------------------------------------------------------*/

/**
 * factr_gauss_elim - factor a matrix by Gauss-Doolittle elimination
 * @n: order of the matrix
 * @a: column-major matrix, overwritten by its unit lower triangular
 *     factor below the diagonal and its upper triangular factor U on
 *     and above it
 * @ip: receives the 1-based row each pivot step swaps in
 * @ndim: leading dimension of @a
 *
 * Factors @a using the gauss-doolittle algorithm presented on pages
 * 411-416 of a. ralston--a first course in numerical analysis.
 * comments below refer to comments in ralstons text.
 *
 * Returns: 0, or the 1-based column of the first exactly zero pivot,
 * which leaves U singular, as zgetrf reports
 */
int factr_gauss_elim( int n, complex double *a, int *ip, int ndim)
{
  int r, rm1, rp1, pj, pr, k, j, jp1, i;
  int info = 0;
  double dmax, elmag;
  complex double arj, *scm = NULL;
  mem_array_alloc(&scm, data.np2m);

  // Notice: Un-transposition of the matrix for Gauss elimination
  // was previously performed in this function from the original NEC2
  // code but has been moved to the factr() function because the LAPACK
  // and OpenBLAS calls need it too.  See the for(i,j) nested loop at the
  // top of factr().

  /* step 1 */
  for( r = 0; r < n; r++ )
  {
    for( k = 0; k < n; k++ )
      scm[k]= a[k+r*ndim];

    /* steps 2 and 3 */
    rm1= r;
    if( rm1 > 0)
    {
      for( j = 0; j < rm1; j++ )
      {
        pj= ip[j]-1;
        arj= scm[pj];
        a[j+r*ndim]= arj;
        scm[pj]= scm[j];
        jp1= j+1;

		// This loop is a hotspot and it is non-dependent.  Try to speed it up
		// with CPU pipelining, introduced in GCC v8:
		#ifdef __GNUC__
			#if __GNUC__ >= 8
				#pragma GCC unroll 128
				#pragma GCC ivdep
			#endif
		#endif

        for( i = jp1; i < n; i++ )
          scm[i] -= a[i+j*ndim]* arj;

      } /* for( j = 0; j < rm1; j++ ) */

    } /* if( rm1 >= 0.0) */

    /* step 4 */
    dmax= creal( scm[r]*conj(scm[r]) );

    rp1= r+1;
    ip[r]= rp1;
    if( rp1 < n)
    {
      for( i = rp1; i < n; i++ )
      {
        elmag= creal( scm[i]* conj(scm[i]) );
        if( elmag >= dmax)
        {
          dmax= elmag;
          ip[r]= i+1;
        }
      }
    } /* if( rp1 < n) */

    pr= ip[r]-1;
    a[r+r*ndim]= scm[pr];
    scm[pr]= scm[r];

    /*
     * step 5: an exactly zero pivot leaves the multipliers below it
     * unscaled, and the first one names U singular at its 1-based
     * column, as zgetrf reports
     */
    if( unlikely( (fpclassify( creal(a[r+r*ndim]) ) == FP_ZERO) &&
          (fpclassify( cimag(a[r+r*ndim]) ) == FP_ZERO) ) )
    {
      arj= 1.0;
      if( info == 0 )
        info= rp1;
      else
      {
        /* An earlier column already names U singular */
      }
    }
    else
      arj= 1.0/ a[r+r*ndim];

    for( i = rp1; i < n; i++ )
      a[i+r*ndim]= scm[i]* arj;

  } /* for( r=0; r < n; r++ ) */

  mem_array_free(&scm);

  return info;
}

int factr( int n, complex double *a, int *ip, int ndim)
{
  complex double arj;
  int i, j;

  /* Un-transpose the matrix for Gauss elimination */
  for( i = 1; i < n; i++ )
  {
    for( j = 0; j < i; j++ )
    {
      arj = a[i+j*ndim];
      a[i+j*ndim] = a[j+i*ndim];
      a[j+i*ndim] = arj;
    }
  }

  int32_t info = zgetrf (CblasColMajor, (int32_t)n, (int32_t)n, (void*) a, (int32_t)ndim, ip);
  
  if( info > 0 )
  {
    /*
      The factorization has been completed, but the factor U is exactly singular,
      and division by zero will occur if it is used to solve a system of equations.
    */
    freq_step_diag_raise( &(step_diag_t){ .msg = STEP_MSG_MATRIX_SINGULAR,
        .locus = { .kind = DECK_LOCUS_STRUCTURE } } );
  }
  else if( info < 0 )
    BUG( "zgetrf argument %d is illegal\n", (int)-info );
  else
  {
    /* The factorization succeeded */
  }

  return info;
}


/*-----------------------------------------------------------------------*/

/* lu_diag_ratio() returns the smallest over largest |u(i,i)| of a factored */
/* block, or zero when a diagonal is exactly zero.  The Gauss path and every */
/* loadable library leave U at a[i+i*ndim], so the scan runs once per block */
/* outside the elimination loops. */
static double lu_diag_ratio( int n, const complex double *a, int ndim )
{
  double lo = HUGE_VAL, hi = 0.0, elmag;
  int i;

  for( i = 0; i < n; i++ )
  {
    elmag = cabs( a[i+i*ndim] );
    lo = (elmag < lo) ? elmag : lo;
    hi = (elmag > hi) ? elmag : hi;
  }

  return (fpclassify( hi ) == FP_ZERO) ? 0.0 : lo/ hi;
}

/**
 * weak_pivot_seek() - find the first near-zero pivot of a factored block
 * @n: order of the block
 * @a: column-major factored block, its pivots on the diagonal
 * @ndim: leading dimension of @a
 *
 * A pivot that is not a number is no near-zero one.
 *
 * Return: the pivot's 0-based column, or @n when every pivot reaches
 * PIVOT_MAG_MIN
 */
static int
weak_pivot_seek( int n, const complex double *a, int ndim )
{
  int col = 0;

  while( (col < n) && !dl_flt( cabs( a[col+col*ndim] ), PIVOT_MAG_MIN ) )
    col++;

  return( col );
}

/**
 * weak_pivot_report() - warn when a structure matrix block is nearly singular
 * @n: order of the block
 * @a: column-major factored block, its pivots on the diagonal
 * @ndim: leading dimension of @a
 *
 * The block's first data.np columns hold the currents of the first symmetry
 * cell's segments, and each pair after them the two tangential currents of one
 * of its patches.  The first near-zero pivot shows where the block turned
 * nearly singular, so the warning lists at the card creating that element.
 */
static void
weak_pivot_report( int n, const complex double *a, int ndim )
{
  int col = weak_pivot_seek( n, a, ndim );

  if( col < data.np )
    freq_step_diag_raise( &(step_diag_t){ .msg = STEP_MSG_PIVOT_SEGMENT,
        .locus = { .kind = DECK_LOCUS_SEGMENT, .index = col,
          .part = DECK_PART_POSITION },
        .values = { cabs( a[col+col*ndim] ), PIVOT_MAG_MIN,
          data.segments[col].itag, segment_tag_position( col ) } } );
  else if( col < n )
  {
    int idx = (col - data.np)/ 2;

    /* The template keeps each patch's center in meters behind the segments' */
    freq_step_diag_raise( &(step_diag_t){ .msg = STEP_MSG_PIVOT_PATCH,
        .locus = { .kind = DECK_LOCUS_PATCH, .index = idx,
          .part = DECK_PART_POSITION },
        .values = { cabs( a[col+col*ndim] ), PIVOT_MAG_MIN,
          save.xtemp[data.n+idx], save.ytemp[data.n+idx],
          save.ztemp[data.n+idx] } } );
  }
  else
  {
    /* Every pivot reaches PIVOT_MAG_MIN */
  }
}

/* factrs, for symmetric structure, transforms submatricies to form */
/* matricies of the symmetric modes and calls routine to factor */
/* matricies.  if no symmetry, the routine is called to factor the */
/* complete matrix. */
/* Each factored block warns of its first near-zero pivot. */
/* Returns the smallest pivot ratio over the factored blocks. */
  double
factrs( int np, int nrow, complex double *a, int *ip )
{
  double ratio = 1.0;
  int kk, ka;

  smat.nop = nrow/np;
  for( kk = 0; kk < smat.nop; kk++ )
  {
    ka= kk* np;
    if( factr( np, &a[ka], &ip[ka], nrow ) == 0 )
      weak_pivot_report( np, &a[ka], nrow );
    else
    {
      /* factr() reported the block it failed to factor */
    }

    ratio = fmin( ratio, lu_diag_ratio( np, &a[ka], nrow ) );
  }

  return ratio;
}

/*-----------------------------------------------------------------------*/

/* fblock sets parameters for out-of-core */
/* solution for the primary matrix (a) */
  void
fblock( int nrow, int ncol, int imax, int ipsym )
{
  int i, j, k, ka, kk;
  double phaz, arg;
  complex double deter;

  if( nrow*ncol <= imax)
  {
    matpar.npblk= nrow;
    matpar.nlast= nrow;
    matpar.imat= nrow* ncol;

    if( nrow == ncol)
    {
      matpar.icase=1;
      return;
    }
    else matpar.icase=2;

  } /* if( nrow*ncol <= imax) */

  smat.nop = ncol/nrow;
  if( smat.nop*nrow != ncol)
  {
    pr_err("symmetry error - nrow:%d ncol:%d\n", nrow, ncol);
    Stop( ERR_STOP, _("Symmetry error") );
  }

  /* set up smat.ssx matrix for rotational symmetry. */
  if( ipsym <= 0)
  {
    phaz = M_2PI/smat.nop;

    for( i = 1; i < smat.nop; i++ )
    {
      for( j= i; j < smat.nop; j++ )
      {
        arg= phaz* (double)i * (double)j;
        smat.ssx[i+j*smat.nop]= cmplx( cos( arg), sin( arg));
        smat.ssx[j+i*smat.nop]= smat.ssx[i+j*smat.nop];
      }
    }
    return;

  } /* if( ipsym <= 0) */

  /* set up smat.ssx matrix for plane symmetry */
  kk=1;
  smat.ssx[0]=CPLX_10;

  k = 2;
  for( ka = 1; k != smat.nop; ka++ )
    k *= 2;

  for( k = 0; k < ka; k++ )
  {
    for( i = 0; i < kk; i++ )
    {
      for( j = 0; j < kk; j++ )
      {
        deter= smat.ssx[i+j*smat.nop];
        smat.ssx[i+(j+kk)*smat.nop]= deter;
        smat.ssx[i+kk+(j+kk)*smat.nop]= -deter;
        smat.ssx[i+kk+j*smat.nop]= deter;
      }
    }
    kk *= 2;

  } /* for( k = 0; k < ka; k++ ) */

  return;
}

/*-----------------------------------------------------------------------*/

/* subroutine to solve the matrix equation lu*x=b where l is a unit */
/* lower triangular matrix and u is an upper triangular matrix both */
/* of which are stored in a.  the rhs vector b is input and the */
/* solution is returned through vector b.   (matrix transposed) */
int solve_gauss_elim( int n, complex double *a, int *ip,
    complex double *b, int ndim )
{
  int i, ip1, j, k, pia;
  complex double sum, *scm = NULL;
  mem_array_alloc(&scm, data.np2m);

  /* forward substitution */
  for( i = 0; i < n; i++ )
  {
    pia= ip[i]-1;
    scm[i]= b[pia];
    b[pia]= b[i];
    ip1= i+1;

    if( ip1 < n)
      for( j = ip1; j < n; j++ )
        b[j] -= a[j+i*ndim]* scm[i];
  }

  /* backward substitution */
  for( k = 0; k < n; k++ )
  {
    i= n-k-1;
    sum=CPLX_00;
    ip1= i+1;

    if( ip1 < n)
      for( j = ip1; j < n; j++ )
        sum += a[i+j*ndim]* b[j];

    b[i]=( scm[i]- sum)/ a[i+i*ndim];
  }

  mem_array_free(&scm);

  return 0;
}

int solve( int n, complex double *a, int *ip,
    complex double *b, int ndim )
{
  int info = zgetrs (CblasColMajor, CblasNoTrans, 
    (int)n, 1, (void*) a, (int)ndim, ip, b, (int)n);
  
  if (info != 0) {
    /*
      The factorization has been completed, but the factor U is exactly singular,
      and division by zero will occur if it is used to solve a system of equations. 
    */
    pr_err("Solving Failed: %d\n", info);
  }

  return info;
}


/*-----------------------------------------------------------------------*/

/* subroutine solves, for symmetric structures, handles the */
/* transformation of the right hand side vector and solution */
/* of the matrix eq. */
  void
solves( complex double *a, int *ip,
    complex double *b,  int neq, int nrh,
    int np, int n, int mp, int m)
{
  int npeq, nrow, ic, i, kk, ia, ib, j, k;
  double fnop, fnorm;
  complex double  sum, *scm = NULL;

  npeq= np+ 2*mp;
  smat.nop = neq/npeq;
  fnop= smat.nop;
  fnorm=1.0/ fnop;
  nrow= neq;
  mem_array_alloc(&scm, data.np2m);

  if( smat.nop != 1)
  {
    for( ic = 0; ic < nrh; ic++ )
    {
      if( (n != 0) && (m != 0) )
      {
        for( i = 0; i < neq; i++ )
          scm[i]= b[i+ic*neq];

        kk=2* mp;
        ia= np-1;
        ib= n-1;
        j= np-1;

        for( k = 0; k < smat.nop; k++ )
        {
          if( k != 0 )
          {
            for( i = 0; i < np; i++ )
            {
              ia++;
              j++;
              b[j+ic*neq]= scm[ia];
            }

            if( k == (smat.nop-1) )
              continue;

          } /* if( k != 0 ) */

          for( i = 0; i < kk; i++ )
          {
            ib++;
            j++;
            b[j+ic*neq]= scm[ib];
          }

        } /* for( k = 0; k < smat.nop; k++ ) */

      } /* if( (n != 0) && (m != 0) ) */

      /* transform matrix eq. rhs vector according to symmetry modes */
      for( i = 0; i < npeq; i++ )
      {
        for( k = 0; k < smat.nop; k++ )
        {
          ia= i+ k* npeq;
          scm[k]= b[ia+ic*neq];
        }

        sum= scm[0];
        for( k = 1; k < smat.nop; k++ )
          sum += scm[k];

        b[i+ic*neq]= sum* fnorm;

        for( k = 1; k < smat.nop; k++ )
        {
          ia= i+ k* npeq;
          sum= scm[0];

          for( j = 1; j < smat.nop; j++ )
            sum += scm[j]* conj( smat.ssx[k+j*smat.nop]);

          b[ia+ic*neq]= sum* fnorm;
        }

      } /* for( i = 0; i < npeq; i++ ) */

    } /* for( ic = 0; ic < nrh; ic++ ) */

  } /* if( smat.nop != 1) */

  /* solve each mode equation */
  for( kk = 0; kk < smat.nop; kk++ )
  {
    ia= kk* npeq;
    ib= ia;

    for( ic = 0; ic < nrh; ic++ )
      solve( npeq, &a[ib], &ip[ia], &b[ia+ic*neq], nrow );

  } /* for( kk = 0; kk < smat.nop; kk++ ) */

  if( smat.nop == 1)
  {
    mem_array_free(&scm);
    return;
  }

  /* inverse transform the mode solutions */
  for( ic = 0; ic < nrh; ic++ )
  {
    for( i = 0; i < npeq; i++ )
    {
      for( k = 0; k < smat.nop; k++ )
      {
        ia= i+ k* npeq;
        scm[k]= b[ia+ic*neq];
      }

      sum= scm[0];
      for( k = 1; k < smat.nop; k++ )
        sum += scm[k];

      b[i+ic*neq]= sum;
      for( k = 1; k < smat.nop; k++ )
      {
        ia= i+ k* npeq;
        sum= scm[0];

        for( j = 1; j < smat.nop; j++ )
          sum += scm[j]* smat.ssx[k+j*smat.nop];

        b[ia+ic*neq]= sum;
      }

    } /* for( i = 0; i < npeq; i++ ) */

    if( (n == 0) || (m == 0) )
      continue;

    for( i = 0; i < neq; i++ )
      scm[i]= b[i+ic*neq];

    kk=2* mp;
    ia= np-1;
    ib= n-1;
    j= np-1;

    for( k = 0; k < smat.nop; k++ )
    {
      if( k != 0 )
      {
        for( i = 0; i < np; i++ )
        {
          ia++;
          j++;
          b[ia+ic*neq]= scm[j];
        }

        if( k == smat.nop)
          continue;

      } /* if( k != 0 ) */

      for( i = 0; i < kk; i++ )
      {
        ib++;
        j++;
        b[ib+ic*neq]= scm[j];
      }

    } /* for( k = 0; k < smat.nop; k++ ) */

  } /* for( ic = 0; ic < nrh; ic++ ) */

  mem_array_free(&scm);

  return;
}

/*-----------------------------------------------------------------------*/

