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

#include "radiation.h"
#include "shared.h"

/* Below this |sin(theta)| the maximum sits on the polar axis, whose theta
 * row collapses to one direction and holds no azimuth ring */
#define FR_POLE_EPSILON 1.0e-6

/* Direction-cosine margin placing a sample strictly behind the maximum */
#define FR_REAR_EPSILON 1.0e-6

/* Rear-lobe scan state for one polarization in rdpat_fr_ratios() */
typedef struct
{
  double front_dir[3];      /* unit vector toward the maximum-gain cell */
  double front_cos_phi;     /* cos(phi) of the maximum-gain cell */
  double front_sin_phi;     /* sin(phi) of the maximum-gain cell */
  int front_ith;            /* theta row holding the maximum */
  gboolean ring_defined;    /* the maximum's theta row spans an azimuth ring */
  double best_az_db;        /* strongest azimuth-rear gain, NAN until found */
  double best_sphere_db;    /* strongest hemisphere-rear gain, NAN until found */
} fr_scan_t;

/* Radiation pattern data */

/*-----------------------------------------------------------------------*/

/* Nearest theta grid cell for an angle in degrees. */
  int
fpat_theta_cell( double theta_deg )
{
  if( fpat.dth == 0.0 )
    return 0;

  int j = (int)( (theta_deg - fpat.thets) / fpat.dth + 0.5 );
  if( j < 0 )
    return 0;
  if( j >= fpat.nth )
    return fpat.nth - 1;
  return j;

} /* fpat_theta_cell() */

/*-----------------------------------------------------------------------*/

/* Nearest phi grid cell for an angle in degrees. */
  int
fpat_phi_cell( double phi_deg )
{
  if( fpat.dph == 0.0 )
    return 0;

  /* normalize azimuth into [0,360) so phi_m+180 and negatives resolve */
  phi_deg = fmod( phi_deg, 360.0 );
  if( phi_deg < 0.0 )
    phi_deg += 360.0;

  int k = (int)( (phi_deg - fpat.phis) / fpat.dph + 0.5 );
  if( k < 0 )
    return 0;
  if( k >= fpat.nph )
    return fpat.nph - 1;
  return k;

} /* fpat_phi_cell() */

/*-----------------------------------------------------------------------*/

/**
 * fpat_cell_index() - Flat pattern-grid index of a theta-phi cell
 * @ith: theta cell, 0 to fpat.nth - 1
 * @iph: phi cell, 0 to fpat.nph - 1
 *
 * Return: the index into per-cell pattern arrays, theta varying fastest.
 */
  int
fpat_cell_index( int ith, int iph )
{
  return( ith + iph * fpat.nth );
}

/*-----------------------------------------------------------------------*/

/**
 * fpat_cell_theta() - Theta angle of a pattern-grid row
 * @ith: theta cell, 0 to fpat.nth - 1
 *
 * Return: the theta angle in degrees.
 */
  double
fpat_cell_theta( int ith )
{
  return( fpat.thets + ith * fpat.dth );
}

/*-----------------------------------------------------------------------*/

/**
 * fpat_cell_phi() - Phi angle of a pattern-grid column
 * @iph: phi cell, 0 to fpat.nph - 1
 *
 * Return: the phi angle in degrees.
 */
  double
fpat_cell_phi( int iph )
{
  return( fpat.phis + iph * fpat.dph );
}

/*-----------------------------------------------------------------------*/

/* calculates the xyz components of the electric */
/* field due to surface currents */
static void
fflds( double rox, double roy, double roz,
    complex double *scur, complex double *ex,
    complex double *ey, complex double *ez )
{
  int j, k;
  double arg;
  complex double ct;

  *ex=CPLX_00;
  *ey=CPLX_00;
  *ez=CPLX_00;

  for( j = 0; j < data.m; j++ )
  {
    arg= M_2PI*( rox* data.patches[j].px+ roy* data.patches[j].py+ roz* data.patches[j].pz);
    ct= cmplx( cos( arg)* data.patches[j].pbi, sin( arg)* data.patches[j].pbi);
    k=3*j;
    *ex += scur[k  ]* ct;
    *ey += scur[k+1]* ct;
    *ez += scur[k+2]* ct;
  }

  ct= rox* *ex+ roy* *ey+ roz* *ez;
  *ex= CONST4*( ct* rox- *ex);
  *ey= CONST4*( ct* roy- *ey);
  *ez= CONST4*( ct* roz- *ez);

  return;
}

/*-----------------------------------------------------------------------*/

/* ffld calculates the far zone radiated electric fields, */
/* the factor exp(j*k*r)/(r/lamda) not included */
static void
ffld( double thet, double phi,
    complex double *eth, complex double *eph )
{
  int k, i, ip, jump;
  double phx, phy, roz, rozs, thx, thy, thz, rox, roy;
  double tthet=0.0, darg=0.0, omega, el, sill, top, bot, a;
  double too, boo, b, c, d, rr, ri, arg, dr, rfl, rrz;
  complex double cix=CPLX_00, ciy=CPLX_00, ciz=CPLX_00, ccx=CPLX_00;
  complex double ccy=CPLX_00, ccz=CPLX_00, exa, cdp;
  complex double zrsin, rrv=CPLX_00, rrh=CPLX_00, rrv1=CPLX_00;
  complex double rrh1=CPLX_00, rrv2=CPLX_00, rrh2=CPLX_00;
  complex double tix, tiy, tiz, zscrn, ex=CPLX_00;
  complex double ey=CPLX_00, ez=CPLX_00, gx, gy, gz;
  crnt_t *crnt_step = &crnt_fstep[calc_data.freq_step];

  phx= -sin( phi);
  phy= cos( phi);
  roz= cos( thet);
  rozs= roz;
  thx= roz* phy;
  thy= -roz* phx;
  thz= -sin( thet);
  rox= -thz* phy;
  roy= thz* phx;

  jump = FALSE;
  if( data.n != 0)
  {
    /* loop for structure image if any */
    /* calculation of reflection coeffecients */
    for( k = 0; k < gnd.ksymp; k++ )
    {
      if( k != 0 )
      {
        /* for perfect ground */
        if( gnd.iperf == 1)
        {
          rrv=-CPLX_10;
          rrh=-CPLX_10;
        }
        else
        {
          /* for infinite planar ground */
          zrsin= csqrt(1.0- gnd.zrati* gnd.zrati* thz* thz);
          rrv=-( roz- gnd.zrati* zrsin)/( roz+ gnd.zrati* zrsin);
          rrh=( gnd.zrati* roz- zrsin)/( gnd.zrati* roz+ zrsin);
        } /* if( gnd.iperf == 1) */

        /* for the cliff problem, two reflection coefficients calculated */
        if( gnd.ifar > 1)
        {
          rrv1= rrv;
          rrh1= rrh;
          tthet= tan( thet);

          if( gnd.ifar != 4)
          {
            zrsin= csqrt(1.0- gnd.zrati2* gnd.zrati2* thz* thz);
            rrv2=-( roz- gnd.zrati2* zrsin)/( roz+ gnd.zrati2* zrsin);
            rrh2=( gnd.zrati2* roz- zrsin)/( gnd.zrati2* roz+ zrsin);
            darg= -M_2PI*2.0* gnd.ch* roz;
          }
        } /* if( gnd.ifar > 1) */

        roz= -roz;
        ccx= cix;
        ccy= ciy;
        ccz= ciz;

      } /* if( k != 0 ) */

      cix=CPLX_00;
      ciy=CPLX_00;
      ciz=CPLX_00;

      /* loop over structure segments */
      for( i = 0; i < data.n; i++ )
      {
        omega=-( rox* data.segments[i].cab + roy* data.segments[i].sab + roz* data.segments[i].salp);
        el= M_PI* data.segments[i].si;
        sill= omega* el;
        top= el+ sill;
        bot= el- sill;

        if( fabs( omega) >= 1.0e-7)
          a=2.0* sin( sill)/ omega;
        else
          a=(2.0- omega* omega* el* el/3.0)* el;

        if( fabs( top) >= 1.0e-7)
          too= sin( top)/ top;
        else
          too=1.0- top* top/6.0;

        if( fabs( bot) >= 1.0e-7)
          boo= sin( bot)/ bot;
        else
          boo=1.0- bot* bot/6.0;

        b= el*( boo- too);
        c= el*( boo+ too);
        rr= a* crnt_step->air[i]+ b* crnt_step->bii[i]+ c* crnt_step->cir[i];
        ri= a* crnt_step->aii[i]- b* crnt_step->bir[i]+ c* crnt_step->cii[i];
        arg= M_2PI*(data.segments[i].x * rox+ data.segments[i].y * roy+ data.segments[i].z * roz);

        if( (k != 1) || (gnd.ifar < 2) )
        {
          /* summation for far field integral */
          exa= cmplx( cos( arg), sin( arg))* cmplx( rr, ri);
          cix= cix+ exa* data.segments[i].cab;
          ciy= ciy+ exa* data.segments[i].sab;
          ciz= ciz+ exa* data.segments[i].salp;
          continue;
        }

        /* calculation of image contribution */
        /* in cliff and ground screen problems */

        /* specular point distance */
        dr= data.segments[i].z * tthet;
        d= dr* phy+ data.segments[i].x;
        if( gnd.ifar == 2)
        {
          if(( gnd.cl- d) > 0.0)
          {
            rrv= rrv1;
            rrh= rrh1;
          }
          else
          {
            rrv= rrv2;
            rrh= rrh2;
            arg= arg+ darg;
          }
        } /* if( gnd.ifar == 2) */
        else
        {
          d= sqrt( d*d + (data.segments[i].y-dr*phx)*(data.segments[i].y-dr*phx) );
          if( gnd.ifar == 3)
          {
            if(( gnd.cl- d) > 0.0)
            {
              rrv= rrv1;
              rrh= rrh1;
            }
            else
            {
              rrv= rrv2;
              rrh= rrh2;
              arg= arg+ darg;
            }
          } /* if( gnd.ifar == 3) */
          else
          {
            if(( gnd.scrwl- d) >= 0.0)
            {
              /* radial wire ground screen reflection coefficient */
              d= d+ gnd.t2;
              zscrn= gnd.t1* d* log( d/ gnd.t2);
              zscrn=( zscrn* gnd.zrati)/( ETA* gnd.zrati+ zscrn);
              zrsin= csqrt(1.0- zscrn* zscrn* thz* thz);
              rrv=( roz+ zscrn* zrsin)/(- roz+ zscrn* zrsin);
              rrh=( zscrn* roz+ zrsin)/( zscrn* roz- zrsin);
            } /* if(( gnd.scrwl- d) < 0.0) */
            else
            {
              if( gnd.ifar == 4)
              {
                rrv= rrv1;
                rrh= rrh1;
              } /* if( gnd.ifar == 4) */
              else
              {
                if( gnd.ifar == 5)
                  d= dr* phy+ data.segments[i].x;

                if(( gnd.cl- d) > 0.0)
                {
                  rrv= rrv1;
                  rrh= rrh1;
                }
                else
                {
                  rrv= rrv2;
                  rrh= rrh2;
                  arg= arg+ darg;
                } /* if(( gnd.cl- d) > 0.0) */

              } /* if( gnd.ifar == 4) */

            } /* if(( gnd.scrwl- d) < 0.0) */

          } /* if( gnd.ifar == 3) */

        } /* if( gnd.ifar == 2) */

        /* contribution of each image segment modified by */
        /* reflection coef, for cliff and ground screen problems */
        exa= cmplx( cos( arg), sin( arg))* cmplx( rr, ri);
        tix= exa* data.segments[i].cab;
        tiy= exa* data.segments[i].sab;
        tiz= exa* data.segments[i].salp;
        cdp=( tix* phx+ tiy* phy)*( rrh- rrv);
        cix= cix+ tix* rrv+ cdp* phx;
        ciy= ciy+ tiy* rrv+ cdp* phy;
        ciz= ciz- tiz* rrv;

      } /* for( i = 0; i < n; i++ ) */

      if( k == 0 )
        continue;

      /* calculation of contribution of
       * structure image for infinite ground */
      if( gnd.ifar < 2)
      {
        cdp=( cix* phx+ ciy* phy)*( rrh- rrv);
        cix= ccx+ cix* rrv+ cdp* phx;
        ciy= ccy+ ciy* rrv+ cdp* phy;
        ciz= ccz- ciz* rrv;
      }
      else
      {
        cix= cix+ ccx;
        ciy= ciy+ ccy;
        ciz= ciz+ ccz;
      }

    } /* for( k=0; k < gnd.ksymp; k++ ) */

    if( data.m > 0)
      jump = TRUE;
    else
    {
      *eth = ( cix * thx + ciy * thy + ciz * thz ) * CONST3;
      *eph = ( cix * phx + ciy * phy ) * CONST3;
      return;
    }

  } /* if( n != 0) */

  if( ! jump )
  {
    cix=CPLX_00;
    ciy=CPLX_00;
    ciz=CPLX_00;
  }

  /* electric field components */
  roz= rozs;
  rfl=-1.0;
  for( ip = 0; ip < gnd.ksymp; ip++ )
  {
    rfl= -rfl;
    rrz= roz* rfl;
    fflds( rox, roy, rrz, &crnt_step->cur[data.n], &gx, &gy, &gz);

    if( ip != 1 )
    {
      ex= gx;
      ey= gy;
      ez= gz;
      continue;
    }

    if( gnd.iperf == 1)
    {
      gx= -gx;
      gy= -gy;
      gz= -gz;
    }
    else
    {
      rrv= csqrt(1.0- gnd.zrati* gnd.zrati* thz* thz);
      rrh= gnd.zrati* roz;
      rrh=( rrh- rrv)/( rrh+ rrv);
      rrv= gnd.zrati* rrv;
      rrv=-( roz- rrv)/( roz+ rrv);
      *eth=( gx* phx+ gy* phy)*( rrh- rrv);
      gx= gx* rrv+ *eth* phx;
      gy= gy* rrv+ *eth* phy;
      gz= gz* rrv;

    } /* if( gnd.iperf == 1) */

    ex= ex+ gx;
    ey= ey+ gy;
    ez= ez- gz;

  } /* for( ip = 0; ip < gnd.ksymp; ip++ ) */

  ex = ex + cix * CONST3;
  ey = ey + ciy * CONST3;
  ez = ez + ciz * CONST3;

  *eth = ex * thx + ey * thy + ez * thz;
  *eph = ex * phx + ey * phy;

  return;
}

/*-----------------------------------------------------------------------*/

/* gfld computes the radiated field including ground wave. */
static void
gfld( double rho, double phi, double rz,
    complex double *eth, complex double *epi,
    complex double *erd, complex double ux, int ksymp )
{
  int i, k;
  double b, r, thet, arg, phx, phy, rx, ry;
  double dx, dy, dz, rix, riy, rhs, rhp;
  double rhx, rhy, calp, cbet, sbet, cph;
  double sph, el, rfl, riz, thx, thy, thz;
  double rxyz, rnx, rny, rnz, omega, sill;
  double top, bot, a, too, boo, c, rr, ri;
  complex double cix, ciy, ciz, exa, erv;
  complex double ezv, erh, eph, ezh, ex, ey;
  crnt_t *crnt_step = &crnt_fstep[calc_data.freq_step];

  r= sqrt( rho*rho+ rz*rz );
  if( (ksymp == 1) || (cabs(ux) > .5) || (r > 1.0e5) )
  {
    /* computation of space wave only */
    if( rz >= 1.0e-20)
      thet= atan( rho/ rz);
    else
      thet= M_PI*.5;

    ffld( thet, phi, eth, epi);
    arg= -M_2PI* r;
    exa= cmplx( cos( arg), sin( arg))/ r;
    *eth= *eth* exa;
    *epi= *epi* exa;
    *erd=CPLX_00;
    return;
  } /* if( (ksymp == 1) && (cabs(ux) > .5) && (r > 1.0e5) ) */

  /* computation of space and ground waves. */
  gwav.u= ux;
  gwav.u2= gwav.u* gwav.u;
  phx= -sin( phi);
  phy= cos( phi);
  rx= rho* phy;
  ry= -rho* phx;
  cix=CPLX_00;
  ciy=CPLX_00;
  ciz=CPLX_00;

  /* summation of field from individual segments */
  for( i = 0; i < data.n; i++ )
  {
    dx= data.segments[i].cab;
    dy= data.segments[i].sab;
    dz= data.segments[i].salp;
    rix= rx- data.segments[i].x;
    riy= ry- data.segments[i].y;
    rhs= rix* rix+ riy* riy;
    rhp= sqrt( rhs);

    if( rhp >= 1.0e-6)
    {
      rhx= rix/ rhp;
      rhy= riy/ rhp;
    }
    else
    {
      rhx=1.0;
      rhy=0.0;
    }

    calp=1.0- dz* dz;
    if( calp >= 1.0e-6)
    {
      calp= sqrt( calp);
      cbet= dx/ calp;
      sbet= dy/ calp;
      cph= rhx* cbet+ rhy* sbet;
      sph= rhy* cbet- rhx* sbet;
    }
    else
    {
      cph= rhx;
      sph= rhy;
    }

    el= M_PI* data.segments[i].si;
    rfl=-1.0;

    /* integration of (current)*(phase factor)
     * over segment and image for constant,
     * sine, and cosine current distributions */
    for( k = 0; k < 2; k++ )
    {
      rfl= -rfl;
      riz= rz- data.segments[i].z * rfl;
      rxyz= sqrt( rix* rix+ riy* riy+ riz* riz);
      rnx= rix/ rxyz;
      rny= riy/ rxyz;
      rnz= riz/ rxyz;
      omega=-( rnx* dx+ rny* dy+ rnz* dz* rfl);
      sill= omega* el;
      top= el+ sill;
      bot= el- sill;

      if( fabs( omega) >= 1.0e-7)
        a=2.0* sin( sill)/ omega;
      else
        a=(2.0- omega* omega* el* el/3.0)* el;

      if( fabs( top) >= 1.0e-7)
        too= sin( top)/ top;
      else
        too=1.0- top* top/6.0;

      if( fabs( bot) >= 1.0e-7)
        boo= sin( bot)/ bot;
      else
        boo=1.0- bot* bot/6.0;

      b= el*( boo- too);
      c= el*( boo+ too);
      rr= a* crnt_step->air[i] +
        b* crnt_step->bii[i]+ c* crnt_step->cir[i];
      ri= a* crnt_step->aii[i] -
        b* crnt_step->bir[i]+ c* crnt_step->cii[i];
      arg= M_2PI*(data.segments[i].x *
                  rnx+ data.segments[i].y * rny+ data.segments[i].z * rnz* rfl);
      exa= cmplx( cos( arg), sin( arg))* cmplx( rr, ri)/ M_2PI;

      if( k != 1 )
      {
        gwav.xx1= exa;
        gwav.r1= rxyz;
        gwav.zmh= riz;
        continue;
      }

      gwav.xx2= exa;
      gwav.r2= rxyz;
      gwav.zph= riz;

    } /* for( k = 0; k < 2; k++ ) */

    /* call subroutine to compute the field */
    /* of segment including ground wave. */
    gwave( &erv, &ezv, &erh, &ezh, &eph);
    erh= erh* cph* calp+ erv* dz;
    eph= eph* sph* calp;
    ezh= ezh* cph* calp+ ezv* dz;
    ex= erh* rhx- eph* rhy;
    ey= erh* rhy+ eph* rhx;
    cix= cix+ ex;
    ciy= ciy+ ey;
    ciz= ciz+ ezh;

  } /* for( i = 0; i < n; i++ ) */

  arg= -M_2PI* r;
  exa= cmplx( cos( arg), sin( arg));
  cix= cix* exa;
  ciy= ciy* exa;
  ciz= ciz* exa;
  rnx= rx/ r;
  rny= ry/ r;
  rnz= rz/ r;
  thx= rnz* phy;
  thy= -rnz* phx;
  thz= -rho/ r;
  *eth= cix* thx+ ciy* thy+ ciz* thz;
  *epi= cix* phx+ ciy* phy;
  *erd= cix* rnx+ ciy* rny+ ciz* rnz;

  return;
}

/*-----------------------------------------------------------------------*/

/**
 * Polarized_Gain() - Gain of one polarization at one radiation pattern cell
 * @pol_type: polarization selecting the factor applied to the cell
 * @fstep: frequency step holding the pattern
 * @idx: theta-phi cell within that step's grid
 *
 * Sums the cell's total gain with its polarization factor and saturates the
 * sum at the decibel floor db10() returns for a vanishing field. A
 * polarization carrying no field drives the factor to its own floor, placing
 * the unsaturated sum below every decibel value the field conversion produces.
 *
 * Return: the polarized gain in decibels, at or above the saturation floor.
 */
  double
Polarized_Gain( int pol_type, int fstep, int idx )
{
  double gain = rad_pattern[fstep].gtot[idx] +
    Polarization_Factor( pol_type, fstep, idx);

  if( gain < DB_SATURATION_FLOOR )
    gain = DB_SATURATION_FLOOR;

  return( gain );

} /* Polarized_Gain() */

/*-----------------------------------------------------------------------*/

/**
 * rdpat_fr_ratios() - Store the front-to-rear ratios of one frequency step
 * @fstep: frequency step whose pattern grid and maxima are complete
 *
 * Walks the grid once, visiting every polarization per cell, and keeps the
 * strongest gain in each rear region of that polarization's maximum.  A
 * region holding no sample leaves its ratio NAN.
 */
  static void
rdpat_fr_ratios( int fstep )
{
  fr_scan_t scan[NUM_POL];
  int pol, ith, iph;

  /* Ground-wave fields store no pattern grid; the ratios keep their NAN reset */
  if( gnd.ifar == 1 )
    return;

  /* Resolve each polarization's front direction from its stored maximum */
  for( pol = 0; pol < NUM_POL; pol++ )
  {
    double tht = rad_pattern[fstep].max_gain_tht[pol] * TORAD;
    double phi = rad_pattern[fstep].max_gain_phi[pol] * TORAD;
    double sin_tht = sin( tht );

    scan[pol].front_ith      = fpat_theta_cell( rad_pattern[fstep].max_gain_tht[pol] );
    scan[pol].front_cos_phi  = cos( phi );
    scan[pol].front_sin_phi  = sin( phi );
    scan[pol].front_dir[0]   = sin_tht * scan[pol].front_cos_phi;
    scan[pol].front_dir[1]   = sin_tht * scan[pol].front_sin_phi;
    scan[pol].front_dir[2]   = cos( tht );
    scan[pol].ring_defined   = fabs( sin_tht ) >= FR_POLE_EPSILON;
    scan[pol].best_az_db     = NAN;
    scan[pol].best_sphere_db = NAN;
  }

  /* Keep the strongest gain inside each rear region */
  for( iph = 0; iph < fpat.nph; iph++ )
  {
    double phi = fpat_cell_phi( iph ) * TORAD;
    double cos_phi = cos( phi );
    double sin_phi = sin( phi );

    for( ith = 0; ith < fpat.nth; ith++ )
    {
      double tht = fpat_cell_theta( ith ) * TORAD;
      double sin_tht = sin( tht );
      double dir[3] = { sin_tht * cos_phi, sin_tht * sin_phi, cos(tht) };

      for( pol = 0; pol < NUM_POL; pol++ )
      {
        double gain = Polarized_Gain( pol, fstep, fpat_cell_index(ith, iph) );
        double az_cos = (cos_phi * scan[pol].front_cos_phi) +
          (sin_phi * scan[pol].front_sin_phi);
        double sphere_cos = (dir[0] * scan[pol].front_dir[0]) +
          (dir[1] * scan[pol].front_dir[1]) + (dir[2] * scan[pol].front_dir[2]);

        /* Azimuth rear: the maximum's theta row, beyond 90 degrees of phi;
         * fmax() takes the first sample over the NAN start */
        if( scan[pol].ring_defined && (ith == scan[pol].front_ith) &&
            (az_cos < -FR_REAR_EPSILON) )
          scan[pol].best_az_db = fmax( scan[pol].best_az_db, gain );

        /* Hemisphere rear: every direction on the far side of the maximum */
        if( sphere_cos < -FR_REAR_EPSILON )
          scan[pol].best_sphere_db = fmax( scan[pol].best_sphere_db, gain );

      } /* for( pol = 0; pol < NUM_POL; pol++ ) */
    } /* for( ith = 0; ith < fpat.nth; ith++ ) */
  } /* for( iph = 0; iph < fpat.nph; iph++ ) */

  /* Express each ratio in dB; an unfound rear sample propagates NAN */
  for( pol = 0; pol < NUM_POL; pol++ )
  {
    rad_pattern[fstep].fr_ratio[pol].az_db =
      rad_pattern[fstep].max_gain[pol] - scan[pol].best_az_db;
    rad_pattern[fstep].fr_ratio[pol].sphere_db =
      rad_pattern[fstep].max_gain[pol] - scan[pol].best_sphere_db;
  }

} /* rdpat_fr_ratios() */

/*-----------------------------------------------------------------------*/

/**
 * agt_coverage() - Measure the sphere fraction an average-gain grid covers
 * @agt: average power gain accumulated over one pattern grid
 *
 * Return: the covered solid angle over the 4π steradians of the full sphere;
 * NAN when the grid covers no solid angle.
 */
  double
agt_coverage( const agt_result_t *agt )
{
  return agt->solid_angle / (4.0 * M_PI);

} /* agt_coverage() */

/*-----------------------------------------------------------------------*/

/**
 * agt_efficiency() - Scale the average gain by the covered sphere fraction
 * @agt: average power gain accumulated over one pattern grid
 *
 * Return: the share of input power radiated into the covered directions, in
 * percent; NAN when the grid covers no solid angle.
 */
  double
agt_efficiency( const agt_result_t *agt )
{
  return agt->avg_gain * agt_coverage( agt ) * 100.0;

} /* agt_efficiency() */

/*-----------------------------------------------------------------------*/

/**
 * agt_lossless_bound() - Give the largest average gain a grid's directions admit
 * @agt: average power gain accumulated over one pattern grid
 *
 * A lossless antenna radiating only into the covered directions spreads its
 * 4π of total gain over the covered solid angle.
 *
 * Return: the inverse of the covered sphere fraction; NAN when the grid covers
 * no solid angle.
 */
  double
agt_lossless_bound( const agt_result_t *agt )
{
  return 1.0 / agt_coverage( agt );

} /* agt_lossless_bound() */

/*-----------------------------------------------------------------------*/

/**
 * agt_bound_exceeded() - Test whether an average gain exceeds its lossless bound
 * @agt: average power gain accumulated over one pattern grid
 *
 * A one percent margin absorbs the grid quadrature's error, so only directions
 * sampled twice or a modeling error in the geometry exceed it.
 *
 * Return: TRUE when the average gain exceeds its bound beyond the margin;
 * FALSE otherwise, a grid covering no solid angle included.
 */
  gboolean
agt_bound_exceeded( const agt_result_t *agt )
{
  const double quadrature_margin = 1.01;

  return dl_fgt( agt->avg_gain, agt_lossless_bound( agt ) * quadrature_margin );

} /* agt_bound_exceeded() */

/*-----------------------------------------------------------------------*/

/**
 * agt_sweep_excess() - Count a sweep's steps whose average gain exceeds its
 * lossless bound
 *
 * Reads every step holding a computed pattern; the caller holds
 * freq_data_lock.
 *
 * Return: how many steps hold a computed pattern, how many of them exceed,
 * and the first exceeding step's frequency and average gain record, each NAN
 * when no step exceeds.
 */
  agt_sweep_excess_t
agt_sweep_excess( void )
{
  agt_sweep_excess_t excess = {
    .first_mhz = NAN,
    .first     = { .avg_gain = NAN, .solid_angle = NAN },
  };

  for( int fs = 0; fs < calc_data.steps_total; fs++ )
  {
    if( !save.fstep[fs] || !RDPAT_FSTEP_AVAILABLE(fs) )
      continue;

    excess.computed++;
    if( agt_bound_exceeded(&rad_pattern[fs].agt) )
    {
      if( excess.exceeding == 0 )
      {
        excess.first_mhz = save.freq[fs];
        excess.first     = rad_pattern[fs].agt;
      }
      else
      {
        /* An earlier step holds the first exceeding values */
      }
      excess.exceeding++;
    }
    else
    {
      /* The step's average gain stays within its lossless bound */
    }
  }

  return excess;

} /* agt_sweep_excess() */

/*-----------------------------------------------------------------------*/

/* compute radiation pattern, gain, normalized gain */
  void
rdpat( void )
{
  int kth, kph, isens;
  double  prad, gcon, gcop;
  double phi, pha, thet;
  double tha, ethm2, ethm;

  /* Average power gain integration variables */
  double pint = 0.0;
  double total_omega = 0.0;
  double da;
  double dph_rad, dth_half;
  double th_lo, th_hi;
  double etha, ephm2, ephm, epha, tilta, emajr2, eminr2;
  double dfaz, axrat, dfaz2, cdfaz, tstor1=0.0, tstor2;
  double gnmn, stilta, gnmj, gnv, gnh, gtot;
  complex double eth, eph, erd;
  int idx, pol; /* Gain buffer and pol type index */
  double gain;


  if( gnd.ifar != 4 )
  {
    gnd.cl= fpat.clt/ data.wlam;
    gnd.ch= fpat.cht/ data.wlam;
    gnd.zrati2= csqrt(1.0/ cmplx(fpat.epsr2,- fpat.sig2* data.wlam*59.96));
  }

  /* Calculate radiation pattern data */
  /*** For applied voltage excitation ***/
  if( (fpat.ixtyp == 0) || (fpat.ixtyp == 5) )
  {
    gcop= data.wlam* data.wlam* M_2PI/(376.73* fpat.pinr);
    prad= fpat.pinr- fpat.ploss- fpat.pnlr;
    gcon= gcop;
    if( fpat.ipd != 0)
      gcon *= fpat.pinr/ prad;
  }
  else if( fpat.ixtyp == 4) /*** For elementary current source ***/
  {
    fpat.pinr=394.510* calc_data.xpr6*
      calc_data.xpr6* data.wlam* data.wlam;
    gcop= data.wlam* data.wlam*M_2PI/(376.73* fpat.pinr);
    prad= fpat.pinr- fpat.ploss- fpat.pnlr;
    gcon= gcop;
    if( fpat.ipd != 0)
      gcon= gcon* fpat.pinr/ prad;
  }
  else
  {
    /*** Incident field source ***/
    gcon=4.0* M_PI/(1.0+ calc_data.xpr6* calc_data.xpr6);
    gcop= gcon;
  }

  phi  = fpat.phis - fpat.dph;

  /*** Save radiation pattern data ***/
  /* Prime max and min gains and index */
  int fstep = calc_data.freq_step;
  if (fstep < 0)
	  return;

  for( pol = 0; pol < NUM_POL; pol++ )
  {
    rad_pattern[fstep].max_gain[pol] = -10000.0;
    rad_pattern[fstep].min_gain[pol] =  10000.0;
    rad_pattern[fstep].max_gain_idx[pol] = 0;
    rad_pattern[fstep].min_gain_idx[pol] = 0;
    rad_pattern[fstep].max_gain_tht[pol] = 0;
    rad_pattern[fstep].max_gain_phi[pol] = 0;
    rad_pattern[fstep].fr_ratio[pol] =
      (fr_ratio_t){ .az_db = NAN, .sphere_db = NAN };
  }

  /* Initialize for average power gain calculation */
  dph_rad = fpat.dph * TORAD;
  dth_half = 0.5 * fpat.dth * TORAD;

  /* Step over theta and phi angles */
  idx = 0;
  for( kph = 1; kph <= fpat.nph; kph++ )
  {
    phi += fpat.dph;
    pha= phi* TORAD;
    thet= fpat.thets - fpat.dth;

    for( kth = 1; kth <= fpat.nth; kth++ )
    {
      thet += fpat.dth;

      tha= thet* TORAD;
      if( gnd.ifar != 1)
        ffld( tha, pha, &eth, &eph);
      else
      {
        gfld( fpat.rfld/data.wlam, pha, thet/data.wlam,
            &eth, &eph, &erd, gnd.zrati, gnd.ksymp);
      }

      ethm2= creal( eth* conj( eth));
      ethm= sqrt( ethm2);
      etha= cang( eth);
      ephm2= creal( eph* conj( eph));
      ephm= sqrt( ephm2);
      epha= cang( eph);

      /* elliptical polarization calc. */
      if( gnd.ifar != 1)
      {
        if( (ethm2 <= 1.0e-20) && (ephm2 <= 1.0e-20) )
        {
          tilta=0.0;
          emajr2=0.0;
          eminr2=0.0;
          axrat=0.0;
          isens= 0;
        }
        else
        {
          dfaz= epha- etha;
          if( epha >= 0.0)
            dfaz2= dfaz-360.0;
          else
            dfaz2= dfaz+360.0;

          if( fabs(dfaz) > fabs(dfaz2) )
            dfaz= dfaz2;

          cdfaz= cos( dfaz* TORAD);
          tstor1= ethm2- ephm2;
          tstor2=2.0* ephm* ethm* cdfaz;
          tilta=atan2( tstor2, tstor1)/2.0;
          stilta= sin( tilta);
          tstor1= tstor1* stilta* stilta;
          tstor2= tstor2* stilta* cos( tilta);
          emajr2= -tstor1+ tstor2+ ethm2;
          eminr2= tstor1- tstor2+ ephm2;
          if( eminr2 < 0.0) eminr2=0.0;

          axrat= sqrt( eminr2/ emajr2);
          if( axrat <= 1.0e-5)
            isens= 1;
          else if( dfaz <= 0.0)
            isens= 2;
          else
            isens= 3;

        } /* if( (ethm2 <= 1.0e-20) && (ephm2 <= 1.0e-20) ) */

        gnmj= db10( gcon* emajr2);
        gnmn= db10( gcon* eminr2);
        gnv = db10( gcon* ethm2);
        gnh = db10( gcon* ephm2);
        gtot= db10( gcon* (ethm2+ ephm2) );

        switch( fpat.inor )
        {
          case 0:
            tstor1= gtot;
            break;

          case 1:
            tstor1= gnmj;
            break;

          case 2:
            tstor1= gnmn;
            break;

          case 3:
            tstor1= gnv;
            break;

          case 4:
            tstor1= gnh;
            break;

          case 5:
            tstor1= gtot;
        }

        /* Save rad pattern gains */
        int fstep = calc_data.freq_step;
		if (fstep < 0)
			return;

        rad_pattern[fstep].gtot[idx] = tstor1;

        /* Save axial ratio, tilt and pol sense */
        if( isens == 2 )
          rad_pattern[fstep].axrt[idx] = -axrat;
        else
          rad_pattern[fstep].axrt[idx] = axrat;
        rad_pattern[fstep].tilt[idx] = tilta;
        rad_pattern[fstep].sens[idx] = isens;

        /* Save the far-zone phasors the quantities above derive from.  The
         * wavelength factor expresses them in volts per meter at the pattern
         * reference; ffld leaves the exp(-jkr)/r propagation factor out and
         * this store keeps it out. */
        rad_pattern[fstep].phasor[idx].eth = eth * data.wlam;
        rad_pattern[fstep].phasor[idx].eph = eph * data.wlam;

        /* Find and save max value of gain and direction */
        for( pol = 0; pol < NUM_POL; pol++ )
        {
          gain = Polarized_Gain( pol, fstep, idx);

          /* Find and save max value of gain and direction */
          if( rad_pattern[fstep].max_gain[pol] < gain )
          {
            rad_pattern[fstep].max_gain[pol]     = gain;
            rad_pattern[fstep].max_gain_tht[pol] = thet;
            rad_pattern[fstep].max_gain_phi[pol] = phi;
            rad_pattern[fstep].max_gain_idx[pol] = idx;
          }

          /* Find and save min value of gain and buffer idx */
          if( rad_pattern[fstep].min_gain[pol] > gain )
          {
            rad_pattern[fstep].min_gain[pol]     = gain;
            rad_pattern[fstep].min_gain_idx[pol] = idx;
          }

        } /* for( pol = 0; pol < NUM_POL; pol++ ) */

        /* Accumulate for average power gain: weight by solid angle element */
        double linear_gain = gcop * (ethm2 + ephm2);

        th_lo = tha - dth_half;
        th_hi = tha + dth_half;
        if( kth == 1 )
          th_lo = tha;
        if( kth == fpat.nth )
          th_hi = tha;

        /* Weight phi by the half intervals on each side of the sample, so a
         * lone phi sample spans no solid angle */
        da = fabs( dph_rad * (cos(th_lo) - cos(th_hi)) );
        da *= 0.5 * (double)( (kph > 1) + (kph < fpat.nph) );

        pint += linear_gain * da;
        total_omega += da;

        idx++;
        continue;
      } /* if( gnd.ifar != 1) */

    } /* for( kth = 1; kth <= fpat.nth; kth++ ) */
  } /* for( kph = 1; kph <= fpat.nph; kph++ ) */

  rdpat_fr_ratios( fstep );

  /* Output average gain ratio: normalize by accumulated solid angle */
  if( total_omega > 1.0e-20 )
  {
    pint = pint / total_omega;
    rad_pattern[fstep].agt =
      (agt_result_t){ .avg_gain = pint, .solid_angle = total_omega };
    double avg_gain_dbi = 10.0 * log10(pint);

    /* Efficiency: ratio of actual gain to theoretical maximum */
    double efficiency_pct = agt_efficiency( &rad_pattern[fstep].agt );

    pr_notice(_("Average gain: %.4f (%.2f dBi), efficiency: %.1f%%, solid angle: %.4f * pi sr\n"),
        pint, avg_gain_dbi, efficiency_pct, total_omega / M_PI);
  }
  else
  {
    /* Mark the average gain unavailable when the grid covers no solid angle */
    rad_pattern[fstep].agt =
      (agt_result_t){ .avg_gain = NAN, .solid_angle = NAN };
  }

  return;

} /* void rdpat() */

/*-----------------------------------------------------------------------*/

