package main

import (
	"context"
	"encoding/csv"
	"errors"
	"fmt"
	"io"
	"math"
	"os"
	"slices"
	"sort"
	"strconv"
	"time"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	constants "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/constants"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

// kHudBotKeyMark in the plugin.
const botKeyBase = 0xB0700000000

func playerKey(player *common.Player) uint64 {
	if player.SteamID64 != 0 {
		return player.SteamID64
	}
	return botKeyBase | uint64(player.EntityID)
}

func hasIdentity(player *common.Player) bool {
	return player.SteamID64 != 0 || player.IsBot
}

type shotSource int

const (
	fromFireBullets shotSource = iota
	fromGameEvents
	fromLastShotTime
	shotSourceCount
)

type track struct {
	entry        playerEntry
	records      []record
	shots        [shotSourceCount][]uint8
	hasButtons   bool
	hasModifier  bool
	modifier     float32
	modifierTick int
	modifierPawn uint16
	hasPunch     bool
	punchBase    int64
	punchPawn    uint16
	kicks        []kickEntry
}

type collector struct {
	parser             *demoinfocs.Parser
	firstTick          int
	lastTick           int
	tracks             map[uint64]*track
	order              []uint64
	pending            []pendingShot
	lastClip           map[uint64]int
	fired, dry         [shotSourceCount]int
	counts             map[string]int
	isMatchStarted     bool
	pendingFireBullets []pendingFireBullets
	fireBullets        []firedShot
	kills              []collectedKill
	freezeEndTick      int
	isBombPlanted      bool
	hurts              []collectedHurt
	err                error
	stop               context.CancelFunc
}

// The file holds a record for every tick between the first and the last, and a damaged demo can name any tick.
const maxDemoTicks = 4 * 60 * 60 * 128

func checkTick(first, tick int) error {
	if tick < first {
		return fmt.Errorf("tick %d comes before the demo's first, %d", tick, first)
	}
	if tick-first >= maxDemoTicks {
		return fmt.Errorf("tick %d is over 4 hours after the demo's first, %d", tick, first)
	}
	return nil
}

type collectedHurt struct {
	tick         int
	attacker     uint64
	damagesEnemy bool
}

const hurtWindow = 2

func matchHurts(shots []firedShot, hurts []collectedHurt) (unmatched int) {
	tickOf := func(i int) int { return int(shots[i].entry.tick) }
	byPlayer := map[uint64][]int{}
	for i, s := range shots {
		byPlayer[s.key] = append(byPlayer[s.key], i)
	}
	for _, own := range byPlayer {
		sort.SliceStable(own, func(a, b int) bool { return tickOf(own[a]) < tickOf(own[b]) })
	}
	for _, h := range hurts {
		own := byPlayer[h.attacker]
		i := sort.Search(len(own), func(i int) bool { return tickOf(own[i]) > h.tick }) - 1
		best := -1
		if i >= 0 && h.tick-tickOf(own[i]) <= hurtWindow {
			best = own[i]
		} else if i+1 < len(own) && tickOf(own[i+1])-h.tick <= 1 {
			best = own[i+1]
		}
		if best < 0 {
			unmatched++
			continue
		}
		if h.damagesEnemy {
			shots[best].entry.flags |= shotHitsEnemy
		}
	}
	return unmatched
}

type collectedKill struct {
	killer, victim, assister uint64
	entry                    killEntry
}

type pendingShot struct {
	tick   int
	player *common.Player
	source shotSource
}

type pendingFireBullets struct {
	key             uint64
	pawn            *sendtables.Entity
	weapon          *sendtables.Entity
	entry           shotEntry
	punchBaseBefore float64
}

type firedShot struct {
	key   uint64
	entry shotEntry
}

const handleIndexMask = 1<<14 - 1

func (c *collector) trackOf(player *common.Player) *track {
	key := playerKey(player)
	t := c.tracks[key]
	if t == nil {
		t = &track{entry: playerEntry{steamID: player.SteamID64, controllerIndex: uint32(player.EntityID), name: player.Name}}
		c.tracks[key] = t
		c.order = append(c.order, key)
	}
	return t
}

func (t *track) index(tick, firstTick int) int {
	i := tick - firstTick
	for len(t.records) <= i {
		t.records = append(t.records, record{})
		for source := range t.shots {
			t.shots[source] = append(t.shots[source], 0)
		}
	}
	return i
}

func floatProperty(entity *sendtables.Entity, name string) (float32, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case float32:
		return v, true
	case float64:
		return float32(v), true
	}
	return 0, false
}

func intProperty(entity *sendtables.Entity, name string) (int64, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case int32:
		return int64(v), true
	case int64:
		return v, true
	case uint32:
		return int64(v), true
	case uint64:
		return int64(v), true
	case uint8:
		return int64(v), true
	case uint16:
		return int64(v), true
	case int8:
		return int64(v), true
	case int16:
		return int64(v), true
	case bool:
		if v {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

func boolProperty(entity *sendtables.Entity, name string) (bool, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return false, false
	}
	if v, isBool := value.Any.(bool); isBool {
		return v, true
	}
	n, isInt := intProperty(entity, name)
	return n != 0, isInt
}

func angleProperty(entity *sendtables.Entity, name string) ([3]float32, bool) {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return [3]float32{}, false
	}
	v, ok := value.Any.([3]float32)
	return v, ok
}

func itemDefOf(entity *sendtables.Entity) (int64, bool) {
	def, ok := intProperty(entity, "m_iItemDefinitionIndex")
	if !ok {
		def, ok = intProperty(entity, "m_AttributeManager.m_Item.m_iItemDefinitionIndex")
	}
	return def, ok
}

// As the plugin's HudReadPawn and HudReadWeaponAt. CS2 decodes the demo's m_vecVelocity into m_vecServerVelocity.
func recordOf(player *common.Player, hasButtons bool) record {
	var r record
	pawn := player.PlayerPawnEntity()
	if pawn == nil {
		return r
	}
	r.flags |= recordPresent
	if pawn.ID() > 0 && pawn.ID() <= math.MaxUint16 {
		r.pawnIndex = uint16(pawn.ID())
	}

	lifeState, ok := intProperty(pawn, "m_lifeState")
	if (ok && lifeState == 0) || (!ok && player.IsAlive()) {
		r.flags |= recordAlive
	}

	vx, okX := floatProperty(pawn, "m_vecVelocity.m_vecX")
	vy, okY := floatProperty(pawn, "m_vecVelocity.m_vecY")
	if okX && okY {
		r.vx, r.vy = vx, vy
		r.flags |= recordHasVelocity
	}

	if ground, ok := pawn.PropertyValue("m_hGroundEntity"); ok && ground.Any != nil {
		r.onGround = triOf(ground.Handle() != constants.InvalidEntityHandleSource2, true)
	}
	if scoped, ok := boolProperty(pawn, "m_bIsScoped"); ok {
		r.isScoped = triOf(scoped, true)
	}
	if flags, ok := intProperty(pawn, "m_fFlags"); ok {
		r.isCrouched = triOf(flags&flDucking != 0, true)
	}

	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		def, ok := itemDefOf(weapon.Entity)
		if ok && def > 0 && def <= math.MaxUint16 {
			r.itemDef = uint16(def)
		}
		if mode, ok := intProperty(weapon.Entity, "m_weaponMode"); ok && (mode == 0 || mode == 1) {
			r.weaponMode = triOf(mode == 1, true)
		}
	}

	if hasButtons {
		r.buttons = player.ButtonsPressedState
		r.flags |= recordHasButtons
	}
	return r
}

func isGun(equipment common.EquipmentType) bool {
	switch equipment.Class() {
	case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		return true
	default:
		return false
	}
}

// An unknown definition counts: a gun newer than demoinfocs.
func isFireBulletsGun(def uint32) bool {
	equipment := common.EquipmentIndexMapping[uint64(def)]
	return isGun(equipment) || equipment.Class() == common.EqClassUnknown
}

// The record arrives ahead of its tick's entity update: the shooter's entities still hold the tick before.
func (c *collector) onFireBullets(m *msg.CMsgTEFireBullets) {
	state := c.parser.GameState()
	def := m.GetItemDefIndex()
	if !isFireBulletsGun(def) || def > math.MaxUint16 {
		c.counts["fire_bullets not a gun"]++
		return
	}
	player := state.Participants().FindByPawnHandle(uint64(m.GetPlayer()))
	pawn := player.PlayerPawnEntity()
	if player == nil || pawn == nil || pawn.ID() != int(m.GetPlayer()&handleIndexMask) || !hasIdentity(player) {
		c.counts["fire_bullets without a shooter"]++
		return
	}

	e := shotEntry{
		tick: int32(state.IngameTick()), itemDef: uint16(def),
		inaccuracy: m.GetInaccuracy(), spread: m.GetSpread(), recoilIndexBefore: unknownFloat,
		inaccuracyMove: unknownFloat, inaccuracyAir: unknownFloat, penaltyBefore: unknownFloat, penaltyAfter: unknownFloat,
		punchBefore: [3]float32{unknownFloat, unknownFloat, unknownFloat}, punchSinceBefore: unknownFloat,
		punchAfter: [3]float32{unknownFloat, unknownFloat, unknownFloat}, punchSinceAfter: unknownFloat,
		aimPunchPitch: unknownFloat, aimPunchYaw: unknownFloat,
	}
	if m.GetMode() == 1 {
		e.flags |= shotModeSecondary
	}
	if extra := m.GetExtra(); extra != nil {
		e.flags |= shotHasExtra
		e.inaccuracyMove, e.inaccuracyAir = extra.GetInaccuracyMove(), extra.GetInaccuracyAir()
		if punch := extra.GetAimPunch(); punch != nil {
			e.aimPunchPitch, e.aimPunchYaw = punch.GetX(), punch.GetY()
		}
	}

	weapon := firingWeapon(player, def)
	if weapon != nil {
		if penalty, ok := floatProperty(weapon, "m_fAccuracyPenalty"); ok {
			e.penaltyBefore = penalty
		}
		if index, ok := floatProperty(weapon, "m_flRecoilIndex"); ok {
			e.recoilIndexBefore = index
		}
	} else {
		c.counts["fire_bullets without the weapon"]++
	}

	pending := pendingFireBullets{key: playerKey(player), pawn: pawn, weapon: weapon, punchBaseBefore: math.NaN()}
	if angle, ok := angleProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
		if base, ok := intProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseTick"); ok {
			e.punchBefore, pending.punchBaseBefore = angle, float64(base)/2
		}
	}
	pending.entry = e
	c.trackOf(player)
	c.pendingFireBullets = append(c.pendingFireBullets, pending)
}

func firingWeapon(player *common.Player, def uint32) *sendtables.Entity {
	isDef := func(weapon *common.Equipment) bool {
		if weapon == nil || weapon.Entity == nil {
			return false
		}
		d, ok := itemDefOf(weapon.Entity)
		return ok && d == int64(def)
	}
	if active := player.ActiveWeapon(); isDef(active) {
		return active.Entity
	}
	for _, held := range player.Weapons() {
		if isDef(held) {
			return held.Entity
		}
	}
	return nil
}

func (c *collector) finishFireBullets(f pendingFireBullets) {
	entities := c.parser.GameState().Entities()
	e := f.entry
	if f.weapon != nil && entities[f.weapon.ID()] == f.weapon {
		if penalty, ok := floatProperty(f.weapon, "m_fAccuracyPenalty"); ok {
			e.penaltyAfter = penalty
		}
	}
	if entities[f.pawn.ID()] == f.pawn {
		// The shot writes its predictable base half a tick after itself.
		attack := math.NaN()
		base, okBase := intProperty(f.pawn, "m_pAimPunchServices.m_predictableBaseTick")
		interp, okInterp := floatProperty(f.pawn, "m_pAimPunchServices.m_predictableBaseTickInterpAmount")
		if okBase && okInterp && base > 0 {
			attack = float64(base)/2 + float64(interp) - 0.5
		}
		e.punchSinceBefore = float32(attack - f.punchBaseBefore)
		if angle, ok := angleProperty(f.pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
			if punchBase, ok := intProperty(f.pawn, "m_pAimPunchServices.m_unpredictableBaseTick"); ok {
				e.punchAfter, e.punchSinceAfter = angle, float32(attack-float64(punchBase)/2)
			}
		}
		lifeState, okLife := intProperty(f.pawn, "m_lifeState")
		health, okHealth := intProperty(f.pawn, "m_iHealth")
		if (okLife && lifeState != 0) || (okHealth && health <= 0) {
			e.flags |= shotShooterDied
		}
	}
	if c.firstTick < 0 || int(e.tick) < c.firstTick {
		c.counts["fire_bullets before the first tick"]++
		return
	}
	t := c.tracks[f.key]
	i := t.index(int(e.tick), c.firstTick)
	counts := t.shots[fromFireBullets]
	if counts[i] == math.MaxUint8 {
		c.counts["fire_bullets over 255 a tick"]++
		return
	}
	counts[i]++
	c.fireBullets = append(c.fireBullets, firedShot{f.key, e})
	if e.flags&shotShooterDied != 0 {
		c.counts["fire_bullets died"]++
	}
}

func clipOf(player *common.Player) (int, bool) {
	weapon := player.ActiveWeapon()
	if weapon == nil || weapon.Entity == nil {
		return 0, false
	}
	return weapon.AmmoInMagazine(), true
}

func (c *collector) onFrameDone() {
	state := c.parser.GameState()
	if tick := state.IngameTick(); c.err == nil && c.firstTick >= 0 && tick > 0 {
		c.err = checkTick(c.firstTick, tick)
	}
	if c.err != nil {
		c.stop()
		return
	}

	for _, shot := range c.pending {
		before, seen := c.lastClip[playerKey(shot.player)]
		now, ok := clipOf(shot.player)
		if seen && ok && before == 0 && now == 0 {
			c.dry[shot.source]++
			continue
		}
		if c.firstTick < 0 || shot.tick < c.firstTick {
			continue
		}
		t := c.trackOf(shot.player)
		i := t.index(shot.tick, c.firstTick)
		if counts := t.shots[shot.source]; counts[i] < math.MaxUint8 {
			counts[i]++
		}
		c.fired[shot.source]++
	}
	c.pending = c.pending[:0]

	tick := state.IngameTick()
	if tick > 0 && tick != c.lastTick {
		if c.firstTick < 0 {
			c.firstTick = tick
		}
		if tick > c.lastTick {
			c.lastTick = tick
		}
		for _, player := range state.Participants().Playing() {
			if player == nil || !hasIdentity(player) {
				continue
			}
			t := c.trackOf(player)
			i := t.index(tick, c.firstTick)
			r := recordOf(player, t.hasButtons)
			t.noteModifier(player, tick, &r)
			t.notePunch(player, tick, r.pawnIndex)
			if c.isMatchStarted && !state.IsWarmupPeriod() {
				r.flags |= recordInMatch
			}
			t.records[i] = r
			if player.Name != "" {
				t.entry.name = player.Name
			}
		}
	}

	for _, f := range c.pendingFireBullets {
		c.finishFireBullets(f)
	}
	c.pendingFireBullets = c.pendingFireBullets[:0]

	for _, player := range state.Participants().Playing() {
		key := playerKey(player)
		if clip, ok := clipOf(player); ok {
			c.lastClip[key] = clip
		} else {
			delete(c.lastClip, key)
		}
	}
}

func (c *collector) onKill(e events.Kill) {
	if e.Victim == nil {
		c.counts["kill without a victim"]++
		return
	}
	state := c.parser.GameState()
	tick := state.IngameTick()
	if c.firstTick < 0 || tick < c.firstTick {
		c.counts["kill before the first tick"]++
		return
	}
	k := killEntry{tick: int32(tick), roundSeconds: unknownFloat, roundTimeSeconds: unknownFloat,
		distance: unknownFloat, round: uint16(state.TotalRoundsPlayed() + 1)}
	if e.Weapon != nil {
		k.weapon = e.Weapon.String()
		if e.Weapon.Entity != nil {
			if def, ok := itemDefOf(e.Weapon.Entity); ok && def > 0 && def <= math.MaxUint16 {
				k.itemDef = uint16(def)
			}
		}
	}
	for flag, is := range map[uint16]bool{killHeadshot: e.IsHeadshot, killWallbang: e.IsWallBang(),
		killThroughSmoke: e.ThroughSmoke, killNoScope: e.NoScope, killAttackerBlind: e.AttackerBlind,
		killFlashAssist: e.AssistedFlash, killAfterPlant: c.isBombPlanted,
		killInMatch: c.isMatchStarted && !state.IsWarmupPeriod()} {
		if is {
			k.flags |= flag
		}
	}
	if rate := c.parser.TickRate(); rate > 0 && c.freezeEndTick >= 0 && tick >= c.freezeEndTick {
		k.roundSeconds = float32(float64(tick-c.freezeEndTick) * (1 / rate))
	}
	if roundTime, err := state.Rules().RoundTime(); err == nil && roundTime > 0 {
		k.roundTimeSeconds = float32(roundTime.Seconds())
	}

	collected := collectedKill{entry: k, victim: playerKey(e.Victim)}
	c.trackOf(e.Victim)
	if e.Killer != nil {
		collected.killer = playerKey(e.Killer)
		c.trackOf(e.Killer)
		if e.Killer != e.Victim {
			if e.Killer.Team == e.Victim.Team {
				collected.entry.flags |= killTeamKill
			}
			collected.entry.distance = float32(e.Killer.Position().Sub(e.Victim.Position()).Norm())
		}
	}
	if e.Assister != nil {
		collected.assister = playerKey(e.Assister)
		c.trackOf(e.Assister)
	}
	c.kills = append(c.kills, collected)
}

// As the plugin's HudHitDetector.
func (t *track) noteModifier(player *common.Player, tick int, r *record) {
	pawn := player.PlayerPawnEntity()
	modifier, ok := float32(0), false
	if pawn != nil && r.flags&recordAlive != 0 {
		modifier, ok = floatProperty(pawn, "m_flVelocityModifier")
	}
	if !ok {
		t.hasModifier = false
		return
	}
	r.flags |= recordModifierRead
	r.modifier = modifier
	if t.hasModifier && t.modifierTick == tick-1 && t.modifierPawn == r.pawnIndex {
		r.flags |= recordHasModifier
		if modifier < t.modifier-hitMinDrop {
			r.flags |= recordHit
		}
	}
	t.hasModifier, t.modifier, t.modifierTick, t.modifierPawn = true, modifier, tick, r.pawnIndex
}

// m_unpredictableBaseTick counts the pawn's own ticks, not the demo's: a change marks a hit, not its value.
func (t *track) notePunch(player *common.Player, tick int, pawnIndex uint16) {
	pawn := player.PlayerPawnEntity()
	base, ok := int64(0), false
	if pawn != nil {
		base, ok = intProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseTick")
	}
	if !ok {
		t.hasPunch = false
		return
	}
	if t.hasPunch && t.punchPawn == pawnIndex && base != t.punchBase && base != 0 {
		if angle, ok := angleProperty(pawn, "m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
			t.kicks = append(t.kicks, kickEntry{tick: int32(tick), angle: angle})
		}
	}
	t.hasPunch, t.punchBase, t.punchPawn = true, base, pawnIndex
}

// What a demo's history file holds, and the counts run prints.
type history struct {
	header         fileHeader
	players        []playerEntry
	rows           [][]record
	table          []shotEntry
	kills          []killEntry
	kicks          []kickEntry
	c              *collector
	source         shotSource
	unmatchedHurts int
	isCutShort     bool
}

func (h *history) write(w io.Writer) error {
	return writeFile(w, h.header, h.players, h.rows, h.table, h.kills, h.kicks)
}

// readDemo reads a demo of size bytes; name is for error messages.
func readDemo(in io.Reader, size uint64, name string) (*history, error) {
	parser := demoinfocs.NewParser(in)
	defer parser.Close()

	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	c := &collector{parser: parser, stop: stop, firstTick: -1, lastTick: -1, tracks: map[uint64]*track{}, lastClip: map[uint64]int{},
		counts: map[string]int{}, freezeEndTick: -1}

	parser.RegisterNetMessageHandler(c.onFireBullets)
	parser.RegisterEventHandler(func(e events.PlayerButtonsStateUpdate) {
		if e.Player != nil {
			c.trackOf(e.Player).hasButtons = true
		}
	})
	parser.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Shooter != nil && e.Weapon != nil && isGun(e.Weapon.Type) {
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), e.Shooter, fromLastShotTime})
		}
	})
	parser.RegisterEventHandler(func(e events.GenericGameEvent) {
		if e.Name != "weapon_fire" {
			return
		}
		if !isGun(common.MapEquipment(e.Data["weapon"].GetValString())) {
			return
		}
		// As demoinfocs's playerByUserID32 reads userid.
		var player *common.Player
		if key := e.Data["userid"]; key != nil {
			userID := key.GetValShort()
			if userID <= math.MaxUint16 {
				userID &= 0xff
			}
			player = parser.GameState().Participants().AllByUserID()[int(userID)]
		}
		if player == nil && e.Data["userid_pawn"] != nil {
			player = parser.GameState().Participants().FindByPawnHandle(uint64(e.Data["userid_pawn"].GetValLong()))
		}
		if player != nil {
			c.pending = append(c.pending, pendingShot{parser.GameState().IngameTick(), player, fromGameEvents})
		}
	})

	var fileHeaderMessage *msg.CDemoFileHeader
	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) { fileHeaderMessage = m })
	parser.RegisterEventHandler(func(events.RoundFreezetimeEnd) {
		if !parser.GameState().IsWarmupPeriod() {
			c.isMatchStarted = true
		}
		c.freezeEndTick = parser.GameState().IngameTick()
	})
	parser.RegisterEventHandler(func(events.RoundStart) {
		c.freezeEndTick = -1
		c.isBombPlanted = false
	})
	parser.RegisterEventHandler(func(events.BombPlanted) { c.isBombPlanted = true })
	parser.RegisterEventHandler(c.onKill)
	parser.RegisterEventHandler(func(e events.PlayerHurt) {
		if e.Attacker == nil || e.Player == nil || e.Weapon == nil || !isGun(e.Weapon.Type) {
			return
		}
		attacker := playerKey(e.Attacker)
		c.hurts = append(c.hurts, collectedHurt{tick: parser.GameState().IngameTick(), attacker: attacker,
			damagesEnemy: attacker != playerKey(e.Player) && e.Attacker.Team != e.Player.Team && e.HealthDamage > 0})
	})
	parser.RegisterEventHandler(func(events.FrameDone) { c.onFrameDone() })

	parseErr := parser.ParseToEnd(ctx)
	if c.err != nil {
		return nil, fmt.Errorf("parsing %s: %w", name, c.err)
	}
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return nil, fmt.Errorf("parsing %s: %w", name, parseErr)
	}
	if c.firstTick < 0 {
		return nil, fmt.Errorf("%s has no ticks with players", name)
	}

	header := fileHeader{
		firstTick: int32(c.firstTick),
		tickCount: int32(c.lastTick - c.firstTick + 1),
		demoSize:  size,
	}
	if rate := parser.TickRate(); rate > 0 {
		header.tickInterval = float32(1 / rate)
	}
	if fileHeaderMessage != nil {
		header.mapName = fileHeaderMessage.GetMapName()
	}
	source := fromLastShotTime
	switch {
	case len(c.fireBullets) > 0:
		source = fromFireBullets
		header.flags |= flagShotTable
	case c.fired[fromGameEvents] > 0:
		source = fromGameEvents
		header.flags |= flagShotsFromGameEvents
	}

	players := make([]playerEntry, 0, len(c.order))
	rows := make([][]record, 0, len(c.order))
	playerIndex := map[uint64]uint32{}
	for _, key := range c.order {
		t := c.tracks[key]
		t.index(c.lastTick, c.firstTick)
		for i := range t.records {
			t.records[i].shots = t.shots[source][i]
		}
		playerIndex[key] = uint32(len(players))
		players = append(players, t.entry)
		rows = append(rows, t.records)
	}
	unmatchedHurts := matchHurts(c.fireBullets, c.hurts)
	table := make([]shotEntry, 0, len(c.fireBullets))
	for _, f := range c.fireBullets {
		e := f.entry
		e.playerIndex = playerIndex[f.key]
		table = append(table, e)
	}
	sort.SliceStable(table, func(i, j int) bool {
		if table[i].tick != table[j].tick {
			return table[i].tick < table[j].tick
		}
		return table[i].playerIndex < table[j].playerIndex
	})

	kills := make([]killEntry, 0, len(c.kills))
	indexOf := func(key uint64) uint32 {
		if index, ok := playerIndex[key]; ok && key != 0 {
			return index
		}
		return noPlayer
	}
	for _, k := range c.kills {
		e := k.entry
		e.killer, e.victim, e.assister = indexOf(k.killer), indexOf(k.victim), indexOf(k.assister)
		if e.victim == noPlayer {
			continue
		}
		kills = append(kills, e)
	}
	sort.SliceStable(kills, func(i, j int) bool { return kills[i].tick < kills[j].tick })

	var kicks []kickEntry
	for _, key := range c.order {
		for _, k := range c.tracks[key].kicks {
			k.playerIndex = playerIndex[key]
			kicks = append(kicks, k)
		}
	}
	sort.SliceStable(kicks, func(i, j int) bool {
		if kicks[i].tick != kicks[j].tick {
			return kicks[i].tick < kicks[j].tick
		}
		return kicks[i].playerIndex < kicks[j].playerIndex
	})
	// The parser's tick can go back and read a tick twice.
	kicks = slices.CompactFunc(kicks, func(a, b kickEntry) bool {
		return a.tick == b.tick && a.playerIndex == b.playerIndex
	})

	return &history{header: header, players: players, rows: rows, table: table, kills: kills, kicks: kicks, c: c,
		source: source, unmatchedHurts: unmatchedHurts, isCutShort: parseErr != nil}, nil
}

// A failure to write the output, not to read the demo.
var errCantWrite = errors.New("can't write the output")

func save(h *history, outPath, csvPath string) error {
	partial := outPath + ".partial"
	out, err := os.Create(partial)
	if err != nil {
		return err
	}
	err = h.write(out)
	if closeErr := out.Close(); err == nil {
		err = closeErr
	}
	if err == nil && csvPath != "" {
		err = writeCSV(csvPath, h.header, h.players, h.rows)
	}
	if err == nil {
		err = os.Rename(partial, outPath)
	}
	if err != nil {
		os.Remove(partial)
	}
	return err
}

func run(demoPath, outPath, csvPath string) error {
	started := time.Now()
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()
	info, err := in.Stat()
	if err != nil {
		return err
	}
	h, err := readDemo(in, uint64(info.Size()), demoPath)
	if err != nil {
		return err
	}
	header, players, table, kills, kicks := h.header, h.players, h.table, h.kills, h.kicks
	c, source, unmatchedHurts := h.c, h.source, h.unmatchedHurts
	if err := save(h, outPath, csvPath); err != nil {
		return fmt.Errorf("%w: %w", errCantWrite, err)
	}

	switch source {
	case fromFireBullets:
		fmt.Printf("%s: map %s, %d players, ticks %d to %d, %d shots from FireBullets records (%d fired on the tick "+
			"the shooter died; %d weapon_fire game events, %d dry), %.1f s\n", demoPath, header.mapName, len(players),
			c.firstTick, c.lastTick, len(table), c.counts["fire_bullets died"], c.fired[fromGameEvents],
			c.dry[fromGameEvents], time.Since(started).Seconds())
		hitting := 0
		for _, e := range table {
			if e.flags&shotHitsEnemy != 0 {
				hitting++
			}
		}
		fmt.Printf("  %d shots damaged an enemy (%d gun player_hurt events, %d without a shot)\n", hitting,
			len(c.hurts), unmatchedHurts)
		for _, kind := range []string{"fire_bullets not a gun", "fire_bullets without a shooter",
			"fire_bullets without the weapon", "fire_bullets before the first tick", "fire_bullets over 255 a tick"} {
			if c.counts[kind] > 0 {
				fmt.Printf("  %s: %d\n", kind, c.counts[kind])
			}
		}
	default:
		name := "m_fLastShotTime"
		if source == fromGameEvents {
			name = "weapon_fire game events"
		}
		fmt.Printf("%s: map %s, %d players, ticks %d to %d, no FireBullets records: %d shots from %s (%d dry clicks "+
			"left out), %.1f s\n", demoPath, header.mapName, len(players), c.firstTick, c.lastTick, c.fired[source],
			name, c.dry[source], time.Since(started).Seconds())
	}
	inMatch := 0
	for _, k := range kills {
		if k.flags&killInMatch != 0 {
			inMatch++
		}
	}
	fmt.Printf("  %d kills, %d of them in the match\n", len(kills), inMatch)
	fmt.Printf("  %d hit punches\n", len(kicks))
	for _, kind := range []string{"kill without a victim", "kill before the first tick"} {
		if c.counts[kind] > 0 {
			fmt.Printf("  %s: %d\n", kind, c.counts[kind])
		}
	}
	if h.isCutShort {
		fmt.Println("  the demo ends abruptly")
	}
	return nil
}

type csvRow struct {
	record
	tick   int
	player playerEntry
}

func (r csvRow) flag(bit uint8) string {
	if r.flags&bit != 0 {
		return "1"
	}
	return "0"
}

func triText(t triState) string {
	switch t {
	case yes:
		return "1"
	case no:
		return "0"
	}
	return "-1"
}

func velocityText(v float32) string {
	return strconv.FormatFloat(float64(v), 'f', 4, 32)
}

var csvColumns = []struct {
	name  string
	value func(r csvRow) string
}{
	{"tick", func(r csvRow) string { return strconv.Itoa(r.tick) }},
	{"steamid", func(r csvRow) string { return strconv.FormatUint(r.player.steamID, 10) }},
	{"controller", func(r csvRow) string { return strconv.Itoa(int(r.player.controllerIndex)) }},
	{"present", func(csvRow) string { return "1" }},
	{"alive", func(r csvRow) string { return r.flag(recordAlive) }},
	{"has_velocity", func(r csvRow) string { return r.flag(recordHasVelocity) }},
	{"vx", func(r csvRow) string { return velocityText(r.vx) }},
	{"vy", func(r csvRow) string { return velocityText(r.vy) }},
	{"speed", func(r csvRow) string { return velocityText(float32(math.Sqrt(float64(r.vx*r.vx + r.vy*r.vy)))) }},
	{"has_buttons", func(r csvRow) string { return r.flag(recordHasButtons) }},
	{"buttons", func(r csvRow) string { return strconv.FormatUint(r.buttons, 10) }},
	{"item_def", func(r csvRow) string { return strconv.Itoa(int(r.itemDef)) }},
	{"pawn", func(r csvRow) string { return strconv.Itoa(int(r.pawnIndex)) }},
	{"on_ground", func(r csvRow) string { return triText(r.onGround) }},
	{"scoped", func(r csvRow) string { return triText(r.isScoped) }},
	{"weapon_mode", func(r csvRow) string { return triText(r.weaponMode) }},
	{"shots", func(r csvRow) string { return strconv.Itoa(int(r.shots)) }},
	{"has_modifier", func(r csvRow) string { return r.flag(recordHasModifier) }},
	{"hit", func(r csvRow) string { return r.flag(recordHit) }},
	{"modifier", func(r csvRow) string {
		if r.flags&recordModifierRead == 0 {
			return ""
		}
		return strconv.FormatFloat(float64(r.modifier), 'f', 6, 32)
	}},
	{"in_match", func(r csvRow) string { return r.flag(recordInMatch) }},
	{"crouched", func(r csvRow) string { return triText(r.isCrouched) }},
}

func writeCSV(path string, header fileHeader, players []playerEntry, rows [][]record) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	w := csv.NewWriter(file)
	line := make([]string, len(csvColumns))
	for i, c := range csvColumns {
		line[i] = c.name
	}
	w.Write(line)
	for p, records := range rows {
		for i, r := range records {
			if r.flags&recordPresent == 0 {
				continue
			}
			row := csvRow{record: r, tick: int(header.firstTick) + i, player: players[p]}
			for k, c := range csvColumns {
				line[k] = c.value(row)
			}
			w.Write(line)
		}
	}
	w.Flush()
	return errors.Join(w.Error(), file.Close())
}
