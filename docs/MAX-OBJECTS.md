# Max objects in native Live 12.4.7

Which Max for Live objects load inside native Live on Linux. Measured on Live 12.4.7 Suite (Max 9.1.5) with this
shim, by creating every object name Max knows (1815: refpages, object lists, externals, abstractions; RNBO and
gen-only operators excluded) in a running Live, one at a time, and reading what Max made of it.

"Known to work" below means **Max creates the object without errors or a crash**. It does not prove every feature
of every object. Live 12.4.16 has not been measured.

## Summary

| Status | Count | Meaning |
| --- | ---: | --- |
| Known to work | 1520 | created, real class |
| Needs a separate fix | 121 | crash Live without an expat binding fix (not in this PR); created with it |
| Needs arguments or fails to load | 52 | object exists, but not created without arguments, or a library is missing |
| Not available | 112 | "No such object" in this Max |
| Crash | 9 | crash Live when created |
| Not tested | 1 | `instancing.mesh` |

Checked by hand with Edit in Max: a `cycle~ 440` and a `live.dial` created in the editor and saved; after saving,
Live lists the dial as a device parameter and it can be set.

## Crash (9)

`fftin~`, `fftout~`, `fractasticSounds_end`, `geometricDreams_end`, `live.param~`, `mc.abl.dsp.pitchestimator~`, `mc.loudness~`, `mc.sfizz~`, `rnbo~`

`fftin~`/`fftout~` are only valid inside `pfft~`; the `mc.*` entries wrap objects from the next section. Not
root-caused.

## Needs arguments or fails to load (52)

- Missing Intel IPP (`ippsFree`): `abl.device.spectralresonator~`, `abl.device.spectraltime~`,
  `abl.dsp.pitchestimator~`.
- No video engine ("could not load viddll video engine"): `jit.movie`, `jit.grab`, `jit.record`,
  `jit.gl.movie`, `jit.gl.grab`, `jit.avc`, `jit.vcr`, `jit.qt.*`, `playlist`.
- Bullet physics: `jit.phys.world` fails to load; the other `jit.phys.*` and `jit.gl.physdraw` need a world.
- `loudness~`, `sfizz~`: unresolved symbols.
- Exist but need arguments: `if`, `s`, `v`, `value`, `pv`, `vexpr`, `sprintf`, `pfft~`, `polybuffer~`,
  `udpsend`, `stretch~`, `adstatus`, `linedrive`, `amxd~`, `mc.*`/`mcs.*` wrappers, `plugsend~`,
  `plugreceive~`.

Full list: `abl.device.spectralresonator~`, `abl.device.spectraltime~`, `abl.dsp.pitchestimator~`, `adstatus`, `amxd~`, `if`, `jit.avc`, `jit.gl.grab`, `jit.gl.movie`, `jit.gl.physdraw`, `jit.grab`, `jit.movie`, `jit.phys.6dof`, `jit.phys.barslide`, `jit.phys.body`, `jit.phys.conetwist`, `jit.phys.ghost`, `jit.phys.hinge`, `jit.phys.multiple`, `jit.phys.picker`, `jit.phys.point2point`, `jit.phys.world`, `jit.qt.grab`, `jit.qt.movie`, `jit.qt.record`, `jit.record`, `jit.vcr`, `linedrive`, `loudness~`, `ls.central`, `mc.amxd~`, `mc.peek~`, `mc.pfft~`, `mc.wrapper~`, `mcs.amxd~`, `mcs.loudness~`, `mcs.sfizz~`, `pfft~`, `playlist`, `plugreceive~`, `plugsend~`, `polybuffer~`, `pv`, `remote_resource`, `s`, `sfizz~`, `sprintf`, `stretch~`, `udpsend`, `v`, `value`, `vexpr`

## Needs a separate fix (121)

Every object that loads a `.jxs` shader (`jit.gl.slab`/`jit.gl.pix` users, `jit.fx.*`, Vizzie `vz.*`,
`pass.*`, `tf.*`, `pbr.*`, GL example abstractions). The Max runtime binds the system's expat instead of the
one Live is built with; XML parsing fails and Live crashes. Binding the runtime's `XML_*` to Live's expat fixes
all of them; that fix is a separate change.

`3patternjoinr`, `average.color.mipmap`, `cubemap.6camera.capture`, `depth.sort.billboards`, `geometricDreams_start`, `instancing.wobbly.wordpad`, `jit.fx.an.max`, `jit.fx.an.mean`, `jit.fx.blur`, `jit.fx.brcosa`, `jit.fx.bsort`, `jit.fx.cf.bilateral`, `jit.fx.cf.directional`, `jit.fx.cf.kuwahara`, `jit.fx.cf.radial`, `jit.fx.cf.sharpen`, `jit.fx.cf.tiltshift`, `jit.fx.co.accum`, `jit.fx.co.additive`, `jit.fx.co.alphablend`, `jit.fx.co.average`, `jit.fx.co.brightlight`, `jit.fx.co.burn`, `jit.fx.co.chromakey`, `jit.fx.co.darken`, `jit.fx.co.difference`, `jit.fx.co.dodge`, `jit.fx.co.exclude`, `jit.fx.co.freeze`, `jit.fx.co.glow`, `jit.fx.co.hardlight`, `jit.fx.co.heat`, `jit.fx.co.inverse`, `jit.fx.co.lighten`, `jit.fx.co.lumakey`, `jit.fx.co.multiply`, `jit.fx.co.negate`, `jit.fx.co.normal`, `jit.fx.co.overlay`, `jit.fx.co.reflect`, `jit.fx.co.screen`, `jit.fx.co.softlight`, `jit.fx.co.stamp`, `jit.fx.co.subtractive`, `jit.fx.concat`, `jit.fx.conway`, `jit.fx.crt`, `jit.fx.delay`, `jit.fx.dimmap`, `jit.fx.eclipse`, `jit.fx.ge.flowfield`, `jit.fx.ge.lineinterp`, `jit.fx.ge.pattern`, `jit.fx.ge.randlines`, `jit.fx.grain`, `jit.fx.hue`, `jit.fx.lin2srgb`, `jit.fx.multiplex`, `jit.fx.pixelsorting`, `jit.fx.repos`, `jit.fx.rgb2luma`, `jit.fx.rota`, `jit.fx.slide`, `jit.fx.sobel`, `jit.fx.srgb2lin`, `jit.fx.subtexture`, `jit.fx.threshold`, `jit.fx.tp.delay`, `jit.fx.tp.filter`, `jit.fx.tp.warp`, `jit.fx.tr.dissolve`, `jit.fx.tr.gridwipe`, `jit.fx.tr.huefade`, `jit.fx.tr.rotfade`, `jit.fx.tr.shrinkwipe`, `jit.fx.tr.slide`, `jit.fx.tr.vignettes`, `jit.fx.tr.xfade`, `jit.fx.tr.zoomfade`, `jit.fx.vhs`, `jit.fx.wake`, `jit.gl.bfg`, `jit.gl.slab`, `jit.ui.number`, `jit.ui.toggle`, `jxs.include.raymarch.basic`, `molten.bismuth`, `pass.atmospheric.fog`, `pass.dof-hq.bokeh`, `pass.restir.gi`, `pass.vignette`, `pbr.ibl`, `point.mode.basic`, `shadertoy.buffers.goo`, `tb.pl.disco.duck`, `tex3d.bfg.distort`, `tf.curl.noise`, `tf.flock`, `tf.galaxy.chickens`, `tf.oil.water`, `tf.particles.billboard`, `tf.particles.fx`, `tf.strange.attractors`, `tf.vecfield.2tex`, `tracr`, `vz.1patternmappr`, `vz.3patternjoinr`, `vz.3patternmappr`, `vz.bfgener8r`, `vz.colorizr`, `vz.easemappr`, `vz.modemixr`, `vz.posterizr`, `vz.solarizr`, `vz.technicolor8r`, `vz.tessel8r`, `vz.texture2matrix`, `vz.tracr`, `vz.trans4mr`, `vz.twirlr`, `weighted.blended.oit`

## Not available (112)

Mostly Vizzie 1 (`*r` names), `mira.*`, `mxj`, `node.debug`, the `plug*` VST-host objects and editor-only
objects.

`2routr`, `2switchr`, `4datamixr`, `4dataroutr`, `4mixr`, `4oscil8r`, `alphablendr`, `analyzr`, `attractr`, `audio2vizzie`, `audiosplittr`, `beapconvertr`, `brcosr`, `chromakeyr`, `clickr`, `croppr`, `cyclr`, `datamanglr`, `dataroutr`, `dataslidr`, `datasplittr`, `dataswitchr`, `delayr`, `downsamplr`, `embossr`, `eyedroppr`, `fadr`, `feedr`, `foggr`, `followr`, `fractalizr`, `freezr`, `grabbr`, `gridgrabbr`, `hi`, `husalir`, `interpol8r`, `invertr`, `jit.broadcast`, `jit.desktop`, `jit.displays`, `jit.dx.grab`, `jit.dx.videoout`, `jit.freeframe`, `jit.lcd`, `jit.qt.broadcast`, `jit.qt.effect`, `jit.qt.videoout`, `jit.uldl`, `jittr`, `jweb~`, `kaleidr`, `live.device`, `mappr`, `mc.jit.movie~`, `mediatr`, `midigrabbr`, `minmaxr`, `mira.frame`, `mira.motion`, `mira.multitouch`, `mixfadr`, `moviefoldr`, `mutil8r`, `mxj`, `nanoctrlr`, `node.debug`, `oper8r`, `oscil8r`, `pannr`, `patchroutr`, `patternizr`, `pixl8r`, `player`, `plugconfig`, `plugmidiin`, `plugmidiout`, `plugmod`, `plugmorph`, `plugmultiparam`, `plugstore`, `pp`, `pptempo`, `pptime`, `primr`, `projectr`, `recordr`, `resamplr`, `rnbo.remote`, `rotatr`, `scanlinr`, `scramblr`, `scribblr`, `scrubbr`, `serial`, `sketchr`, `slidr`, `smoothr`, `snappr`, `spigot~`, `startr`, `togglr`, `twiddlr`, `twistr`, `viewr`, `vizzieconvertr`, `wandr`, `world`, `wypr`, `xfadr`, `zamplr`, `zoomr`

## Known to work (1520)

### Core and MSP (no prefix) (472)

`!-`, `!-~`, `!/`, `!/~`, `!=`, `!=~`, `%`, `%~`, `&`, `&&`, `*`, `*~`, `+`, `+=~`, `+~`, `-`, `-~`, `/`, `/~`, `1patternmappr`, `2input-router`, `2tonr`, `3patternmappr`, `<`, `<<`, `<=`, `<=~`, `<~`, `==`, `==~`, `>`, `>=`, `>=~`, `>>`, `>~`, `CONTROL-panel`, `EFFECT-panel`, `FAMILIES`, `GENERATE-panel`, `GSwitch`, `GSwitch2`, `INPUTOUTPUT-PANEL`, `LFOpoly`, `MIXCOMPOSITE-panel`, `MyAddition`, `Pong`, `TRANSFORM-panel`, `UTILITY-panel`, `a2d`, `absolutepath`, `active`, `adc~`, `additivoice2`, `adoutput~`, `adsrmoog~`, `alsaseq`, `anal`, `atoi`, `attrui`, `audiofile-load-handler`, `audiounit~`, `autopattr`, `avplayr`, `b`, `bangbang`, `bass_voice`, `bdband2`, `bdband_poly`, `begin~`, `bfgenerator_UI`, `bgcolor`, `bitand~`, `bitnot~`, `bitor~`, `bitsafe~`, `bitshift~`, `bitxor~`, `bondo`, `borax`, `bucket`, `buddy`, `bufconvolve~`, `buffer~`, `buffir~`, `bufresample~`, `bufreverse~`, `ca1d`, `capture`, `capture~`, `cascade~`, `chucker~`, `clip`, `clip~`, `clochevoice`, `clocker`, `closebang`, `coll`, `colorpicker`, `combine`, `conformpath`, `console`, `cosx~`, `count_by`, `count~`, `cpuclock`, `crosspatch`, `cull_face.2pass.transparent.faces`, `cverb~`, `cycle`, `dac~`, `data-handler`, `data-handler-L`, `data_gen`, `data_smoother`, `date`, `decide`, `decode`, `defer`, `deferlow`, `degrade~`, `del`, `detonate`, `dialog`, `distorted_controls`, `dropfile`, `dspstate~`, `dsptime~`, `elasticAudio_end`, `elasticAudio_start`, `equals~`, `error`, `exact_menu`, `example_data`, `ezadc~`, `ezdac~`, `fbinshift~`, `fffb~`, `fftinfo~`, `fft~`, `filedate`, `filein`, `filepath`, `filewatch`, `filterdesign`, `filterdetail`, `filtergraph~`, `float`, `flonum`, `flush`, `folder`, `follow`, `fontlist`, `forward`, `fpic`, `fractal_controls`, `fractal_fbm_controls`, `fractal_hetero_controls`, `fractal_hybrid_controls`, `fractal_multi_controls`, `fractal_rigid_controls`, `fractasticSounds_start`, `frameaccum~`, `frameaverage~`, `framedelta~`, `framesmooth~`, `framesnap~`, `frame~`, `freebang`, `fromsymbol`, `fswap`, `funbuff`, `function`, `funnel`, `gen`, `gestalt`, `getattr`, `ggate`, `gizmo~`, `grab`, `grabbr_controls`, `greaterthaneq~`, `greaterthan~`, `gridmeter~`, `gswitch`, `gswitch2`, `hint`, `hirt_base_name`, `hirt_cr_info_view`, `hirt_cv_info_view`, `hirt_data_colls`, `hirt_decay_size_pre`, `hirt_eq`, `hirt_eq_sat`, `hirt_file_check`, `hirt_file_ir_display`, `hirt_file_loading`, `hirt_file_picker`, `hirt_file_set`, `hirt_filter_type`, `hirt_folder`, `hirt_gain_and_display`, `hirt_gain_display_single`, `hirt_gain_params`, `hirt_im_info_view`, `hirt_ir`, `hirt_ir_single`, `hirt_loading_scheme`, `hirt_nan_fix`, `hirt_output`, `hirt_output_mini`, `hirt_partition_copy_buffers`, `hirt_partition_early`, `hirt_partition_fix_length`, `hirt_partition_late`, `hirt_size_resample_feed`, `hirt_tab_damp`, `hirt_tab_modulation`, `hirt_tab_position`, `hirt_tab_shape`, `hirt_tabs_offline`, `hirt_tabs_realtime`, `histo`, `hover`, `hslider`, `i`, `ifft~`, `imovie`, `incdec`, `index~`, `info~`, `inlet`, `int`, `ioscbank~`, `iralign~`, `iraverage~`, `irextract~`, `irinvert~`, `irmeasure~`, `irnonlin~`, `irphase~`, `irplapprox~`, `irreference~`, `irstats~`, `irsweeps~`, `irtransaural~`, `irtrimnorm~`, `iruser~`, `irvalue~`, `itable`, `itoa`, `js`, `jsui`, `key`, `keyup`, `kslider`, `lcd`, `led`, `lessthaneq~`, `lessthan~`, `levelmeter~`, `listbox`, `lo_hi_UI_control`, `lumakeyr`, `match`, `matrix`, `matrix2texture`, `matrixctrl`, `mean`, `menubar`, `midictrlr`, `midiinfo`, `midiselect`, `minmax~`, `minus~`, `modifiers`, `modulo~`, `morphfilter~`, `mousefilter`, `mousestate`, `movie`, `mpeconfig`, `mpeformat`, `mpeparse`, `mtr`, `multiSlider`, `multiconvolve~`, `multirange`, `multislider`, `mute~`, `next`, `nodes`, `noise_voronoi_controls`, `noise_voronoi_crackle_controls`, `noise_voronoi_id_controls`, `noise_voronoi_smooth_controls`, `noise_voronoise_controls`, `notequals~`, `nrpnin`, `nrpnout`, `nslider`, `numkey`, `offer`, `omsinfo`, `onecopy`, `opendialog`, `oscbank~`, `outlet`, `overdrive~`, `p`, `panel`, `past`, `patcherargs`, `pattr`, `pattrforward`, `pattrhub`, `pattrmarker`, `pattrstorage`, `pcontrol`, `phasegroove~`, `pictctrl`, `pictslider`, `pitchshift~`, `planemappr`, `playbar`, `playlist~`, `playr_controls`, `play~`, `plot~`, `plugin~`, `plugout~`, `plugphasor~`, `plugsync~`, `plusequals~`, `plus~`, `poly`, `polymidiin`, `poly~`, `pong`, `pong~`, `preset`, `prob`, `progress`, `pvar`, `qlim`, `qlist`, `qmetro`, `quickthresh`, `r`, `radiogroup`, `ramp~`, `randomizr`, `rangr`, `recordr_controls`, `regexp`, `relativepath`, `repl`, `retune~`, `rgbMusic_end`, `rgbMusic_start`, `rminus`, `rminus~`, `router`, `rpi-configure-audio`, `rpnin`, `rpnout`, `rslider`, `rtin`, `r~`, `savedialog`, `schedule`, `screensize`, `sel`, `seq`, `seq~`, `serialosc`, `serialosc-old`, `serialoscjs-test`, `sfinfo~`, `sflist~`, `sfplay~`, `sfrecord~`, `shape~`, `sinx~`, `snapshot_UI`, `snapshot_controls`, `snowfall~`, `soundCollage_end`, `soundCollage_start`, `spectroscope~`, `spectrumdraw~`, `spell`, `spike~`, `spray`, `standalone`, `stash~`, `stepcounter`, `stepcounter~`, `stepdiv~`, `stepfun~`, `strippath`, `stutter~`, `substitute`, `suspend`, `sustain`, `swatch`, `sxformat`, `sync~`, `s~`, `t`, `tab`, `tabcontroller`, `table`, `table~`, `tanx~`, `tapin~`, `tapout~`, `techno~`, `teeth~`, `test-grid`, `text`, `textbox`, `textbutton`, `textedit`, `texture2matrix`, `thisobject`, `thispatcher`, `thispoly~`, `threadcheck`, `thru`, `timepoint`, `times~`, `togedge`, `tosymbol`, `tremellow_ui`, `typeroute~`, `ubumenu`, `ubutton`, `udpreceive`, `umenu`, `universal`, `uslider`, `v8`, `v8ui`, `vdp`, `vectral~`, `video-handler`, `vstscan`, `vst~`, `vzgl-blackframe`, `vzgl-context`, `vzgl-disable`, `vzgl-object`, `vzgl-outputdim`, `vzgl-pwindow`, `vzgl-routegl`, `vzgl-routemat`, `when`, `xbendin`, `xbendin2`, `xbendout`, `xbendout2`, `xctlin`, `xctlout`, `xnotein`, `xnoteout`, `zeropoint~`, `zigzag~`, `zl`, `zmap`, `zplane~`, `|`, `||`

### 2d.* (1)

`2d.wave~`

### abl.* (73)

`abl.device.autofilter~`, `abl.device.channeleq~`, `abl.device.compressor~`, `abl.device.delay~`, `abl.device.drift.oscUI`, `abl.device.drift~`, `abl.device.drumbuss~`, `abl.device.drumsampler~`, `abl.device.echo~`, `abl.device.limiter~`, `abl.device.redux~`, `abl.device.reverb~`, `abl.device.roar.modulation-matrix`, `abl.device.roar~`, `abl.device.utility~`, `abl.dsp.alternate~`, `abl.dsp.basicshapes~`, `abl.dsp.bitgrunge~`, `abl.dsp.bubble~`, `abl.dsp.chip~`, `abl.dsp.chorus~`, `abl.dsp.compander~`, `abl.dsp.crackle~`, `abl.dsp.darkhall~`, `abl.dsp.dfm~`, `abl.dsp.distortion~`, `abl.dsp.doubler~`, `abl.dsp.dualbasicshapes~`, `abl.dsp.ensemble~`, `abl.dsp.envfollower~`, `abl.dsp.euclid~`, `abl.dsp.expshaper~`, `abl.dsp.extratone~`, `abl.dsp.filterednoise~`, `abl.dsp.filther~`, `abl.dsp.flanger~`, `abl.dsp.fmbass~`, `abl.dsp.foldfm~`, `abl.dsp.fuzz~`, `abl.dsp.harmonicfm~`, `abl.dsp.meldfilter~`, `abl.dsp.meldosc~`, `abl.dsp.modalresonator~`, `abl.dsp.modulator~`, `abl.dsp.noiseloop~`, `abl.dsp.noisyshapes~`, `abl.dsp.overdrive~`, `abl.dsp.phaser~`, `abl.dsp.pitchshifter~`, `abl.dsp.prism~`, `abl.dsp.pulsate~`, `abl.dsp.quartz~`, `abl.dsp.rain~`, `abl.dsp.ramp~`, `abl.dsp.ringmod~`, `abl.dsp.saturator~`, `abl.dsp.shepard~`, `abl.dsp.shimmer~`, `abl.dsp.simplefm~`, `abl.dsp.squarefifth~`, `abl.dsp.squaresync~`, `abl.dsp.stereolfo~`, `abl.dsp.subosc~`, `abl.dsp.swarm~`, `abl.dsp.tarp~`, `abl.dsp.tides~`, `abl.dsp.transform~`, `abl.dsp.transientdesign~`, `abl.dsp.velvetnoise~`, `abl.dsp.vibrato~`, `abl.dsp.vowel~`, `abl.dsp.wander~`, `abl.dsp.waveshaper~`

### add.* (2)

`add.HarmCtrl`, `add.HarmVol`

### analog.* (4)

`analog.Hihat~`, `analog.Kick~`, `analog.Snare~`, `analog.Tom~`

### array.* (19)

`array.at`, `array.every`, `array.foreach`, `array.max`, `array.mean`, `array.mode`, `array.pop`, `array.random`, `array.sect`, `array.shift`, `array.shuffle`, `array.slice`, `array.stddev`, `array.sub`, `array.tostring`, `array.tosymbol`, `array.tuplewise`, `array.unique`, `array.unshift`

### chamber.* (1)

`chamber.Punch~`

### chorus.* (1)

`chorus.dcModulator~`

### coll.* (1)

`coll.codebox`

### comber.* (1)

`comber.Modulate~`

### concat.* (1)

`concat.drawgroups`

### cubemap.* (1)

`cubemap.psychedelic`

### ddg.* (2)

`ddg.mono`, `ddg.velamp`

### dict.* (12)

`dict.codebox`, `dict.deserialize`, `dict.group`, `dict.iter`, `dict.join`, `dict.pack`, `dict.print`, `dict.route`, `dict.serialize`, `dict.slice`, `dict.strip`, `dict.unpack`

### equirect.* (1)

`equirect.360.video`

### feed.* (2)

`feed.fb~`, `feed.tweak`

### frag.* (1)

`frag.stutter_Pshift22~`

### fuzz.* (2)

`fuzz.FilterMode`, `fuzz.clipMode~`

### fx.* (1)

`fx.param.anim`

### gen.* (2)

`gen.codebox`, `gen.codebox~`

### gl3.* (1)

`gl3.sketch.commands`

### granular.* (4)

`granular.Globber~`, `granular.Globule~`, `granular.RandPulse~`, `granular.kitSynthEnv~`

### harm.* (1)

`harm.unitPoly~`

### hirt.* (17)

`hirt.buffer.filter`, `hirt.convolutionreverb~`, `hirt.convolver.realtime~`, `hirt.convolver~`, `hirt.convolvestereo~`, `hirt.convrvrb.realtime~`, `hirt.damping.cascade`, `hirt.dial`, `hirt.dial.linear.only`, `hirt.hammerstein~`, `hirt.irmaker~`, `hirt.linearphasefilter2~`, `hirt.linearphasefilter~`, `hirt.linearphasesection2~`, `hirt.linearphasesection~`, `hirt.size.resample`, `hirt.svfcoeff`

### image.* (1)

`image.drop`

### instancing.* (2)

`instancing.model.anim`, `instancing.multiple`

### jit.* (302)

`jit.!`, `jit.!%`, `jit.!-`, `jit.!/`, `jit.!=`, `jit.!=p`, `jit.!pass`, `jit.%`, `jit.&`, `jit.&&`, `jit.*`, `jit.+`, `jit.+m`, `jit.-`, `jit.-m`, `jit./`, `jit.3m`, `jit.<`, `jit.<<`, `jit.<=`, `jit.<=p`, `jit.<p`, `jit.==`, `jit.==p`, `jit.>`, `jit.>=`, `jit.>=p`, `jit.>>`, `jit.>p`, `jit.^`, `jit.abs`, `jit.absdiff`, `jit.acos`, `jit.acosh`, `jit.add`, `jit.addmod`, `jit.alphablend`, `jit.altern`, `jit.ameba`, `jit.and`, `jit.anim.drive`, `jit.anim.node`, `jit.anim.path`, `jit.argb2ayuv`, `jit.argb2grgb`, `jit.argb2uyvy`, `jit.asin`, `jit.asinh`, `jit.atan`, `jit.atan2`, `jit.atanh`, `jit.avg`, `jit.avg4`, `jit.axis2quat`, `jit.ayuv2argb`, `jit.ayuv2luma`, `jit.ayuv2uyvy`, `jit.bfg`, `jit.bitand`, `jit.bitnot`, `jit.bitor`, `jit.bitxor`, `jit.brass`, `jit.brcosa`, `jit.bsort`, `jit.buffer~`, `jit.catch~`, `jit.ceil`, `jit.cellblock`, `jit.change`, `jit.charmap`, `jit.chromakey`, `jit.clip`, `jit.coerce`, `jit.colorspace`, `jit.concat`, `jit.convolve`, `jit.conway`, `jit.cos`, `jit.cosh`, `jit.cycle`, `jit.demultiplex`, `jit.dimmap`, `jit.dimop`, `jit.div`, `jit.eclipse`, `jit.eq`, `jit.eqp`, `jit.euler2quat`, `jit.exp`, `jit.exp2`, `jit.expr`, `jit.fastblur`, `jit.fft`, `jit.fill`, `jit.findbounds`, `jit.flipdiv`, `jit.flipmod`, `jit.flippass`, `jit.flipsub`, `jit.floor`, `jit.fluoride`, `jit.fold`, `jit.fprint`, `jit.fpsgui`, `jit.fx.alphaglue`, `jit.fx.altern`, `jit.fx.ameba`, `jit.fx.an.min`, `jit.fx.bitcrush`, `jit.fx.brass`, `jit.fx.camera`, `jit.fx.cf.gaussian`, `jit.gen`, `jit.gen.codebox`, `jit.gencoord`, `jit.gl.asyncread`, `jit.gl.buffer`, `jit.gl.camera`, `jit.gl.cornerpin`, `jit.gl.cubemap`, `jit.gl.environment`, `jit.gl.graph`, `jit.gl.gridshape`, `jit.gl.handle`, `jit.gl.isosurf`, `jit.gl.layer`, `jit.gl.light`, `jit.gl.material`, `jit.gl.mesh`, `jit.gl.meshwarp`, `jit.gl.model`, `jit.gl.multiple`, `jit.gl.node`, `jit.gl.nurbs`, `jit.gl.pass`, `jit.gl.path`, `jit.gl.pbr`, `jit.gl.picker`, `jit.gl.pix`, `jit.gl.pix.codebox`, `jit.gl.plato`, `jit.gl.polymovie`, `jit.gl.render`, `jit.gl.shader`, `jit.gl.sketch`, `jit.gl.skybox`, `jit.gl.text`, `jit.gl.text2d`, `jit.gl.text3d`, `jit.gl.textmult`, `jit.gl.texture`, `jit.gl.textureinfo`, `jit.gl.textureset`, `jit.gl.tf`, `jit.gl.videoplane`, `jit.gl.volume`, `jit.glop`, `jit.glue`, `jit.gradient`, `jit.gradient.ui`, `jit.graph`, `jit.grgb2argb`, `jit.gt`, `jit.gte`, `jit.gtep`, `jit.gtp`, `jit.hatch`, `jit.hello`, `jit.histogram`, `jit.hsl2rgb`, `jit.hue`, `jit.hypot`, `jit.iter`, `jit.keyscreen`, `jit.la.determinant`, `jit.la.diagproduct`, `jit.la.inverse`, `jit.la.mult`, `jit.la.trace`, `jit.la.uppertri`, `jit.linden`, `jit.ln`, `jit.log`, `jit.log10`, `jit.log2`, `jit.lshift`, `jit.lt`, `jit.lte`, `jit.ltep`, `jit.ltp`, `jit.luma2ayuv`, `jit.luma2uyvy`, `jit.lumakey`, `jit.map`, `jit.matrix`, `jit.matrixinfo`, `jit.matrixset`, `jit.max`, `jit.mgraphics`, `jit.min`, `jit.mod`, `jit.mult`, `jit.multiplex`, `jit.mxform2d`, `jit.neq`, `jit.neqp`, `jit.net.recv`, `jit.net.send`, `jit.noise`, `jit.normalize`, `jit.not`, `jit.obref`, `jit.op`, `jit.openexr`, `jit.or`, `jit.p.bounds`, `jit.p.shiva`, `jit.p.vishnu`, `jit.pack`, `jit.pass`, `jit.path`, `jit.peek~`, `jit.pix`, `jit.pix.codebox`, `jit.planeop`, `jit.playlist`, `jit.plot`, `jit.plume`, `jit.plur`, `jit.poke~`, `jit.polymovie`, `jit.pow`, `jit.print`, `jit.proxy`, `jit.pwindow`, `jit.pworld`, `jit.qball`, `jit.qfaker`, `jit.quat`, `jit.quat2axis`, `jit.quat2euler`, `jit.release~`, `jit.repos`, `jit.resamp`, `jit.reverse`, `jit.rgb2hsl`, `jit.rgb2luma`, `jit.robcross`, `jit.rota`, `jit.round`, `jit.roy`, `jit.rshift`, `jit.rubix`, `jit.scalebias`, `jit.scanoffset`, `jit.scanslide`, `jit.scanwrap`, `jit.scissors`, `jit.scope`, `jit.shade`, `jit.sin`, `jit.sinh`, `jit.slide`, `jit.sobel`, `jit.spill`, `jit.split`, `jit.sprinkle`, `jit.sqrt`, `jit.str.fromsymbol`, `jit.str.op`, `jit.str.regexp`, `jit.str.tosymbol`, `jit.streak`, `jit.sub`, `jit.submatrix`, `jit.submod`, `jit.tan`, `jit.tanh`, `jit.textfile`, `jit.thin`, `jit.tiffany`, `jit.traffic`, `jit.transpose`, `jit.trunc`, `jit.turtle`, `jit.ui.button`, `jit.ui.canvas`, `jit.ui.group`, `jit.ui.slider`, `jit.unpack`, `jit.uyvy2argb`, `jit.uyvy2ayuv`, `jit.uyvy2luma`, `jit.wake`, `jit.window`, `jit.world`, `jit.wrap`, `jit.xfade`, `jit.|`, `jit.||`, `jit.~`

### jxs.* (2)

`jxs.include.raymarch`, `jxs.include.test`

### lav.* (1)

`lav.Voice~`

### list.* (1)

`list.iter`

### live.* (35)

`live.adsrui`, `live.adsr~`, `live.arrows`, `live.banks`, `live.button`, `live.colors`, `live.comment`, `live.dial`, `live.drop`, `live.function`, `live.gain~`, `live.grid`, `live.line`, `live.map`, `live.menu`, `live.meter~`, `live.miditool.in`, `live.miditool.out`, `live.modulate~`, `live.numbox`, `live.object`, `live.observer`, `live.path`, `live.property`, `live.push`, `live.remote~`, `live.routing`, `live.scope~`, `live.slider`, `live.step`, `live.tab`, `live.testhelper`, `live.text`, `live.thisdevice`, `live.toggle`

### liveui.* (2)

`liveui.map`, `liveui.multimap`

### ls.* (2)

`ls.mono`, `ls.ratelag`

### M4L.* (96)

`M4L.ApiRandFM.voice~`, `M4L.Chooser`, `M4L.LiveParamToSignal`, `M4L.MidiGran.voice`, `M4L.PitchScale.bpatch`, `M4L.PolyBeat.bpatch`, `M4L.RandMatrix.voice`, `M4L.SignalToLiveParam`, `M4L.SignalToLiveParamF`, `M4L.SimpleLFO`, `M4L.StepEcho.voice`, `M4L.api.BuildArpeggio`, `M4L.api.BuildChord`, `M4L.api.ChangeTrackVolume`, `M4L.api.ClipOperationsDisplayPlayStop`, `M4L.api.ClipOperationsScrubLoop`, `M4L.api.ConfigureControlSurface`, `M4L.api.ControlSurfacesPlayingStatus`, `M4L.api.CrossPlatformGrab`, `M4L.api.DeviceParameter`, `M4L.api.DeviceParameterRemote`, `M4L.api.FillComponentListColl`, `M4L.api.FillControlListColl`, `M4L.api.FireSelectedClip`, `M4L.api.FireSelectedScene`, `M4L.api.FormatTuningData`, `M4L.api.GetAllDeviceIds`, `M4L.api.GetAllDeviceParameterIds`, `M4L.api.GetAllTrackIds`, `M4L.api.GetComponentList`, `M4L.api.GetComponentPathByName`, `M4L.api.GetControlList`, `M4L.api.GetControlPathByName`, `M4L.api.GetControlPathByNameByListColl`, `M4L.api.GetCuePointNames`, `M4L.api.GetCuePoints`, `M4L.api.GetDeviceNames`, `M4L.api.GetParameterNames`, `M4L.api.GetSceneCount`, `M4L.api.GetSelectedNotes`, `M4L.api.GetSelectedSceneIndex`, `M4L.api.GetSelectedTrackIndex`, `M4L.api.GetThisCanonicalDevicePath`, `M4L.api.GetTuningSystemId`, `M4L.api.GetVisibleTrackCount`, `M4L.api.InvertNotes`, `M4L.api.ListenToControlValue`, `M4L.api.MIDINoteOperationsPatch`, `M4L.api.MidiNoteOperationsAddNumber`, `M4L.api.MidiNoteOperationsAddStep`, `M4L.api.MidiNoteOperationsScales`, `M4L.api.MoveInScale`, `M4L.api.ObserveTransport`, `M4L.api.ObserveTuningSytem`, `M4L.api.RemoteMatchIdToIndex`, `M4L.api.ReplaceSelectedNotes`, `M4L.api.ReverseNotes`, `M4L.api.SaveInteger`, `M4L.api.SaveLivePath`, `M4L.api.SaveString`, `M4L.api.SelectComponent`, `M4L.api.SelectComponentByListColl`, `M4L.api.SelectControl`, `M4L.api.SelectControlByListColl`, `M4L.api.SelectControlSurface`, `M4L.api.SelectCuePoint`, `M4L.api.SelectDevice`, `M4L.api.SelectMasterTrack`, `M4L.api.SelectNextScene`, `M4L.api.SelectNextTrack`, `M4L.api.SelectParameter`, `M4L.api.SelectPreviousScene`, `M4L.api.SelectPreviousTrack`, `M4L.api.SetSelectedSceneIndex`, `M4L.api.SetSelectedTrackIndex`, `M4L.api.ToggleTransport`, `M4L.api.ValidId`, `M4L.api.VideoThereminDetectAndDisplay`, `M4L.api.dB2Value`, `M4L.bal1~`, `M4L.bal2~`, `M4L.comb2.voice~`, `M4L.cross1~`, `M4L.cross2~`, `M4L.delay.pfft~`, `M4L.dl.transposer~`, `M4L.dl.vdelay~`, `M4L.envfol~`, `M4L.fm.FMvoice~`, `M4L.gain1~`, `M4L.gain2~`, `M4L.pan1~`, `M4L.pan2~`, `M4L.tapdelay.voice~`, `M4L.transp.pfft~`, `M4L.vdelay~`

### mc.* (298)

`mc.!-~`, `mc.!/~`, `mc.!=~`, `mc.%~`, `mc.*~`, `mc.+=~`, `mc.+~`, `mc.-~`, `mc./~`, `mc.2d.wave~`, `mc.<=~`, `mc.<~`, `mc.==~`, `mc.>=~`, `mc.>~`, `mc.abl.dsp.alternate~`, `mc.abl.dsp.basicshapes~`, `mc.abl.dsp.bitgrunge~`, `mc.abl.dsp.bubble~`, `mc.abl.dsp.chip~`, `mc.abl.dsp.chorus~`, `mc.abl.dsp.compander~`, `mc.abl.dsp.crackle~`, `mc.abl.dsp.darkhall~`, `mc.abl.dsp.dfm~`, `mc.abl.dsp.distortion~`, `mc.abl.dsp.doubler~`, `mc.abl.dsp.dualbasicshapes~`, `mc.abl.dsp.ensemble~`, `mc.abl.dsp.envfollower~`, `mc.abl.dsp.euclid~`, `mc.abl.dsp.expshaper~`, `mc.abl.dsp.extratone~`, `mc.abl.dsp.filterednoise~`, `mc.abl.dsp.filther~`, `mc.abl.dsp.flanger~`, `mc.abl.dsp.fmbass~`, `mc.abl.dsp.foldfm~`, `mc.abl.dsp.fuzz~`, `mc.abl.dsp.harmonicfm~`, `mc.abl.dsp.meldfilter~`, `mc.abl.dsp.meldosc~`, `mc.abl.dsp.modalresonator~`, `mc.abl.dsp.modulator~`, `mc.abl.dsp.noiseloop~`, `mc.abl.dsp.noisyshapes~`, `mc.abl.dsp.overdrive~`, `mc.abl.dsp.phaser~`, `mc.abl.dsp.pitchshifter~`, `mc.abl.dsp.prism~`, `mc.abl.dsp.pulsate~`, `mc.abl.dsp.quartz~`, `mc.abl.dsp.rain~`, `mc.abl.dsp.ramp~`, `mc.abl.dsp.ringmod~`, `mc.abl.dsp.saturator~`, `mc.abl.dsp.shepard~`, `mc.abl.dsp.shimmer~`, `mc.abl.dsp.simplefm~`, `mc.abl.dsp.squarefifth~`, `mc.abl.dsp.squaresync~`, `mc.abl.dsp.stereolfo~`, `mc.abl.dsp.subosc~`, `mc.abl.dsp.swarm~`, `mc.abl.dsp.tarp~`, `mc.abl.dsp.tides~`, `mc.abl.dsp.transform~`, `mc.abl.dsp.transientdesign~`, `mc.abl.dsp.velvetnoise~`, `mc.abl.dsp.vibrato~`, `mc.abl.dsp.vowel~`, `mc.abl.dsp.wander~`, `mc.abl.dsp.waveshaper~`, `mc.abs~`, `mc.acosh~`, `mc.acos~`, `mc.adc~`, `mc.adsr~`, `mc.allpass~`, `mc.apply~`, `mc.asinh~`, `mc.asin~`, `mc.assign`, `mc.atan2~`, `mc.atanh~`, `mc.atan~`, `mc.atodb~`, `mc.audiounit~`, `mc.average~`, `mc.avg~`, `mc.biquad~`, `mc.bitand~`, `mc.bitnot~`, `mc.bitor~`, `mc.bitsafe~`, `mc.bitshift~`, `mc.bitxor~`, `mc.buffir~`, `mc.capture~`, `mc.cartopol~`, `mc.cascade~`, `mc.cell`, `mc.change~`, `mc.channelcount~`, `mc.chord~`, `mc.click~`, `mc.clip~`, `mc.combine~`, `mc.comb~`, `mc.cosh~`, `mc.cosx~`, `mc.cos~`, `mc.count~`, `mc.cross~`, `mc.curve~`, `mc.cycle~`, `mc.dac~`, `mc.dbtoa~`, `mc.degrade~`, `mc.deinterleave~`, `mc.delay~`, `mc.deltaclip~`, `mc.delta~`, `mc.div~`, `mc.downsamp~`, `mc.dup~`, `mc.edge~`, `mc.equals~`, `mc.evolve~`, `mc.ezadc~`, `mc.ezdac~`, `mc.fffb~`, `mc.fft~`, `mc.filtercoeff~`, `mc.frameaccum~`, `mc.frameaverage~`, `mc.framedelta~`, `mc.framesmooth~`, `mc.freqshift~`, `mc.ftom~`, `mc.function`, `mc.fzero~`, `mc.gain~`, `mc.gate~`, `mc.gen`, `mc.generate~`, `mc.gen~`, `mc.getattr`, `mc.gradient~`, `mc.greaterthaneq~`, `mc.greaterthan~`, `mc.groove~`, `mc.hilbert~`, `mc.ifft~`, `mc.index~`, `mc.input`, `mc.interleave~`, `mc.in~`, `mc.jit.catch~`, `mc.jit.peek~`, `mc.jit.release~`, `mc.kink~`, `mc.lessthaneq~`, `mc.lessthan~`, `mc.levelmeter~`, `mc.limi~`, `mc.line`, `mc.line~`, `mc.list~`, `mc.live.adsr~`, `mc.live.gain~`, `mc.log~`, `mc.lookup~`, `mc.lores~`, `mc.makelist`, `mc.matrix~`, `mc.maximum~`, `mc.meter~`, `mc.midiplayer~`, `mc.miditarget`, `mc.minimum~`, `mc.minmax~`, `mc.minus~`, `mc.mixdown~`, `mc.modulo~`, `mc.mstosamps~`, `mc.mtof~`, `mc.multiconvolve~`, `mc.multigain~`, `mc.noise~`, `mc.normalize~`, `mc.noteallocator~`, `mc.notequals~`, `mc.number~`, `mc.omx.4band~`, `mc.omx.5band~`, `mc.omx.comp~`, `mc.omx.peaklim~`, `mc.onepole~`, `mc.op~`, `mc.out~`, `mc.overdrive~`, `mc.pack~`, `mc.pattern~`, `mc.peakamp~`, `mc.phasegroove~`, `mc.phaseshift~`, `mc.phasewrap~`, `mc.phasor~`, `mc.pink~`, `mc.pitchshift~`, `mc.playlist~`, `mc.play~`, `mc.plugin~`, `mc.plugout~`, `mc.plugphasor~`, `mc.plusequals~`, `mc.plus~`, `mc.poltocar~`, `mc.poly~`, `mc.pong~`, `mc.pow~`, `mc.rampsmooth~`, `mc.ramp~`, `mc.rand~`, `mc.range~`, `mc.rate~`, `mc.rdiv~`, `mc.receive~`, `mc.record~`, `mc.rect~`, `mc.resize~`, `mc.reson~`, `mc.retune~`, `mc.rminus~`, `mc.round~`, `mc.route`, `mc.r~`, `mc.sah~`, `mc.sampstoms~`, `mc.saw~`, `mc.scale~`, `mc.scope~`, `mc.selector~`, `mc.send~`, `mc.separate~`, `mc.seq~`, `mc.sfplay~`, `mc.sfrecord~`, `mc.shape~`, `mc.sig~`, `mc.sinh~`, `mc.sinx~`, `mc.slide~`, `mc.snapshot~`, `mc.snowfall~`, `mc.snowphasor~`, `mc.spectroscope~`, `mc.spike~`, `mc.sqrt~`, `mc.stash~`, `mc.stepdiv~`, `mc.stepfun~`, `mc.stereo~`, `mc.stutter~`, `mc.subdiv~`, `mc.sum~`, `mc.svf~`, `mc.swing~`, `mc.sync~`, `mc.s~`, `mc.table~`, `mc.tanh~`, `mc.tanx~`, `mc.tapin~`, `mc.tapout~`, `mc.target`, `mc.targetlist`, `mc.teeth~`, `mc.thresh~`, `mc.times~`, `mc.train~`, `mc.transpose~`, `mc.trapezoid~`, `mc.triangle~`, `mc.tri~`, `mc.trunc~`, `mc.twist~`, `mc.unpack~`, `mc.updown~`, `mc.vectral~`, `mc.voiceallocator~`, `mc.vst~`, `mc.wave~`, `mc.what~`, `mc.where~`, `mc.zerox~`, `mc.zigzag~`

### mcp.* (2)

`mcp.record~`, `mcp.sfplay~`

### mcs.* (15)

`mcs.2d.wave~`, `mcs.audiounit~`, `mcs.fffb~`, `mcs.gate~`, `mcs.gen~`, `mcs.groove~`, `mcs.limi~`, `mcs.matrix~`, `mcs.play~`, `mcs.poly~`, `mcs.selector~`, `mcs.sig~`, `mcs.tapout~`, `mcs.vst~`, `mcs.wave~`

### meshwarp.* (1)

`meshwarp.vertex.edit`

### mira.* (18)

`mira.mo.accel`, `mira.mo.compass`, `mira.mo.gravity`, `mira.mo.orientation`, `mira.mo.rawaccel`, `mira.mo.rawgyro`, `mira.mo.rawmagnet`, `mira.mo.rotationrate`, `mira.mt.centroid`, `mira.mt.fingers`, `mira.mt.pinch`, `mira.mt.region`, `mira.mt.rotate`, `mira.mt.swipe`, `mira.mt.tap`, `mira.mt.touch`, `mira.mt.travel`, `mira.mt.velocity`

### n4m.* (1)

`n4m.monitor`

### nebula.* (1)

`nebula.spf`

### node.* (2)

`node.codebox`, `node.script`

### omx.* (4)

`omx.4band~`, `omx.5band~`, `omx.comp~`, `omx.peaklim~`

### osc.* (2)

`osc.codebox`, `osc.packet`

### param.* (1)

`param.osc`

### pass.* (6)

`pass.gamma.correction`, `pass.grain`, `pass.scene.process.glcore`, `pass.ssao.glcore`, `pass.taa`, `pass.tssao.gi.ssr`

### pbr.* (1)

`pbr.map.chooser`

### pend.* (1)

`pend.spread`

### pluggo.* (9)

`pluggo.MiscCtrl`, `pluggo.VoiceExclude`, `pluggo.damp`, `pluggo.dryWet2~`, `pluggo.dryWet3~`, `pluggo.dryWet~`, `pluggo.hip1~`, `pluggo.lop1~`, `pluggo.randomPreset`

### rye.* (1)

`rye.Grain~`

### shadertoy.* (2)

`shadertoy.audio`, `shadertoy.loader`

### shep.* (1)

`shep.oscPoly~`

### spectral.* (1)

`spectral.pfft~`

### speed.* (1)

`speed.rsc2~`

### squirrel.* (4)

`squirrel.Phasor~`, `squirrel.Stereo~`, `squirrel.Voice~`, `squirrel.switch`

### step.* (1)

`step.overplay`

### string.* (18)

`string.append`, `string.at`, `string.bytes`, `string.chars`, `string.contains`, `string.endswith`, `string.fromchars`, `string.fromsymlist`, `string.fromutf8`, `string.passcmp`, `string.replaceall`, `string.slice`, `string.sub`, `string.tolist`, `string.tolower`, `string.trimend`, `string.trimstart`, `string.utf8`

### stutt.* (1)

`stutt.timeView`

### tapped.* (1)

`tapped.Delay~`

### tex3d.* (1)

`tex3d.warpy`

### text.* (1)

`text.codebox`

### tf.* (3)

`tf.basic.locomotion`, `tf.particles.simple`, `tf.sculpt`

### v8.* (1)

`v8.codebox`

### vocal.* (1)

`vocal.Voice~`

### vz.* (17)

`vz.1easemappr`, `vz.2tonr`, `vz.3easemappr`, `vz.averagr`, `vz.avplayr`, `vz.avrecordr`, `vz.foldr`, `vz.lumakeyr`, `vz.matrix2texture`, `vz.midictrlr`, `vz.pinchr`, `vz.planemappr`, `vz.randomizr`, `vz.rangr`, `vz.reflectr`, `vz.sepr8r`, `vz.stretchr`

### warp.* (1)

`warp.Mod~`

### waste.* (2)

`waste.Gainer~`, `waste.OD~`

### wheat.* (1)

`wheat.Poly~`

### world.* (1)

`world.gizmos`

### zl.* (31)

`zl.change`, `zl.compare`, `zl.delace`, `zl.ecils`, `zl.filter`, `zl.group`, `zl.indexmap`, `zl.iter`, `zl.join`, `zl.lace`, `zl.len`, `zl.lookup`, `zl.median`, `zl.mth`, `zl.nth`, `zl.queue`, `zl.reg`, `zl.rev`, `zl.rot`, `zl.scramble`, `zl.sect`, `zl.slice`, `zl.sort`, `zl.stack`, `zl.stream`, `zl.sub`, `zl.sum`, `zl.swap`, `zl.thin`, `zl.union`, `zl.unique`
