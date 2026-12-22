package main

import (
	"bufio"
	"context"
	"encoding/csv"
	"errors"
	"flag"
	"fmt"
	"math"
	"os"
	"slices"
	"strconv"

	demoinfocs "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs"
	common "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/common"
	constants "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/constants"
	events "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/events"
	msg "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/msg"
	option "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/option"
	sendtables "github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/sendtables"
)

func main() {
	demoPath := flag.String("demo", "", "CS2 demo (.dem) to read")
	outPath := flag.String("out", "", "CSV file to write")
	commandsPath := flag.String("usercmds", "", "also write every decoded user command, with the server tick it "+
		"was executed on, to this CSV (full user command parsing, about twice as slow)")
	shotsPath := flag.String("shots", "", "also write every gun shot to this CSV")
	roundsPath := flag.String("rounds", "", "also write every round start to this CSV")
	hurtsPath := flag.String("hurts", "", "also write every player_hurt game event to this CSV")
	flag.Parse()
	if *demoPath == "" || *outPath == "" {
		flag.Usage()
		os.Exit(2)
	}

	if err := writeAll(*demoPath, *outPath, *commandsPath, *shotsPath, *roundsPath, *hurtsPath); err != nil {
		fmt.Fprintln(os.Stderr, "reference:", err)
		os.Exit(1)
	}
}

const partSuffix = ".part"

// Each file gets its name only once the whole demo is read: validate.ps1 takes a file with that name as complete.
func writeAll(demoPath string, paths ...string) error {
	parts := make([]string, len(paths))
	for i, path := range paths {
		if path != "" {
			parts[i] = path + partSuffix
		}
	}
	err := run(demoPath, parts[0], parts[1], parts[2], parts[3], parts[4])
	for i, part := range parts {
		if part == "" {
			continue
		}
		if err != nil {
			os.Remove(part)
		} else if renameErr := os.Rename(part, paths[i]); renameErr != nil {
			err = renameErr
		}
	}
	return err
}

type column[T any] struct {
	name  string
	value func(T) string
}

type csvFile[T any] struct {
	file     *os.File
	buffered *bufio.Writer
	writer   *csv.Writer
	columns  []column[T]
	line     []string
}

func createCSV[T any](path string, columns []column[T]) (*csvFile[T], error) {
	file, err := os.Create(path)
	if err != nil {
		return nil, err
	}
	buffered := bufio.NewWriterSize(file, 1<<20)
	out := &csvFile[T]{file: file, buffered: buffered, writer: csv.NewWriter(buffered), columns: columns,
		line: make([]string, len(columns))}
	for i, c := range columns {
		out.line[i] = c.name
	}
	if err := out.writer.Write(out.line); err != nil {
		file.Close()
		return nil, err
	}
	return out, nil
}

func (f *csvFile[T]) Write(row T) error {
	for i, c := range f.columns {
		f.line[i] = c.value(row)
	}
	return f.writer.Write(f.line)
}

func (f *csvFile[T]) Close() error {
	f.writer.Flush()
	return errors.Join(f.writer.Error(), f.buffered.Flush(), f.file.Close())
}

func isGun(equipment common.EquipmentType) bool {
	switch equipment.Class() {
	case common.EqClassPistols, common.EqClassSMG, common.EqClassHeavy, common.EqClassRifle:
		return true
	default:
		return false
	}
}

type shotRow struct {
	tick                int
	steamID             uint64
	source, weapon, dry string
	fb                  *fireBulletsRow
}

type fireBulletsRow struct {
	itemDef, mode, inaccuracy, spread, recoilIndex  string
	hasExtra, move, air, aimPunchPitch, aimPunchYaw string
	before, after                                   fireBulletsState
	predictableTick, predictableInterp, died        string
	pawn, deaths                                    string
}

func fbColumn(name string, value func(f *fireBulletsRow) string) column[shotRow] {
	return column[shotRow]{name, func(s shotRow) string {
		if s.fb == nil {
			return ""
		}
		return value(s.fb)
	}}
}

// The record's values (Extra's empty without it), then the shooter's at the end of the tick before ("before") and of
// the shot's tick ("after"); "pawn" and "deaths" are the tick before's.
var fbColumns = []column[shotRow]{
	fbColumn("item_def", func(f *fireBulletsRow) string { return f.itemDef }),
	fbColumn("fb_mode", func(f *fireBulletsRow) string { return f.mode }),
	fbColumn("inaccuracy", func(f *fireBulletsRow) string { return f.inaccuracy }),
	fbColumn("spread", func(f *fireBulletsRow) string { return f.spread }),
	fbColumn("recoil_index", func(f *fireBulletsRow) string { return f.recoilIndex }),
	fbColumn("has_extra", func(f *fireBulletsRow) string { return f.hasExtra }),
	fbColumn("inaccuracy_move", func(f *fireBulletsRow) string { return f.move }),
	fbColumn("inaccuracy_air", func(f *fireBulletsRow) string { return f.air }),
	fbColumn("aim_punch_pitch", func(f *fireBulletsRow) string { return f.aimPunchPitch }),
	fbColumn("aim_punch_yaw", func(f *fireBulletsRow) string { return f.aimPunchYaw }),
	fbColumn("penalty_before", func(f *fireBulletsRow) string { return f.before.penalty }),
	fbColumn("penalty_after", func(f *fireBulletsRow) string { return f.after.penalty }),
	fbColumn("on_ground_before", func(f *fireBulletsRow) string { return f.before.onGround }),
	fbColumn("on_ground_after", func(f *fireBulletsRow) string { return f.after.onGround }),
	fbColumn("ducking_before", func(f *fireBulletsRow) string { return f.before.ducking }),
	fbColumn("ducking_after", func(f *fireBulletsRow) string { return f.after.ducking }),
	fbColumn("scoped_before", func(f *fireBulletsRow) string { return f.before.scoped }),
	fbColumn("weapon_mode_before", func(f *fireBulletsRow) string { return f.before.weaponMode }),
	fbColumn("recoil_index_before", func(f *fireBulletsRow) string { return f.before.recoilIndex }),
	fbColumn("scoped_after", func(f *fireBulletsRow) string { return f.after.scoped }),
	fbColumn("weapon_mode_after", func(f *fireBulletsRow) string { return f.after.weaponMode }),
	fbColumn("punch_before_pitch", func(f *fireBulletsRow) string { return f.before.punch[0] }),
	fbColumn("punch_before_yaw", func(f *fireBulletsRow) string { return f.before.punch[1] }),
	fbColumn("punch_before_roll", func(f *fireBulletsRow) string { return f.before.punch[2] }),
	fbColumn("punch_base_tick_before", func(f *fireBulletsRow) string { return f.before.punchBaseTick }),
	fbColumn("punch_after_pitch", func(f *fireBulletsRow) string { return f.after.punch[0] }),
	fbColumn("punch_after_yaw", func(f *fireBulletsRow) string { return f.after.punch[1] }),
	fbColumn("punch_after_roll", func(f *fireBulletsRow) string { return f.after.punch[2] }),
	fbColumn("punch_base_tick_after", func(f *fireBulletsRow) string { return f.after.punchBaseTick }),
	fbColumn("predictable_base_tick_after", func(f *fireBulletsRow) string { return f.predictableTick }),
	fbColumn("predictable_interp_after", func(f *fireBulletsRow) string { return f.predictableInterp }),
	fbColumn("died", func(f *fireBulletsRow) string { return f.died }),
	fbColumn("pawn", func(f *fireBulletsRow) string { return f.pawn }),
	fbColumn("deaths", func(f *fireBulletsRow) string { return f.deaths }),
}

var shotColumns = slices.Concat([]column[shotRow]{
	{"tick", func(s shotRow) string { return strconv.Itoa(s.tick) }},
	{"steamid", func(s shotRow) string { return strconv.FormatUint(s.steamID, 10) }},
	{"source", func(s shotRow) string { return s.source }},
	{"weapon", func(s shotRow) string { return s.weapon }},
	{"dry", func(s shotRow) string { return s.dry }},
}, fbColumns)

type fireBulletsState struct {
	penalty, onGround, ducking, scoped, weaponMode, recoilIndex string
	punch                                                       [3]string
	punchBaseTick                                               string
}

func readFireBulletsState(pawn, weapon *sendtables.Entity) fireBulletsState {
	var s fireBulletsState
	if weapon != nil {
		s.penalty = propertyFloat32(weapon, "m_fAccuracyPenalty")
		s.weaponMode = propertyText(weapon, "m_weaponMode")
		s.recoilIndex = propertyFloat32(weapon, "m_flRecoilIndex")
	}
	if ground, ok := intValue(pawn, "m_hGroundEntity"); ok {
		s.onGround = boolText(uint64(ground) != constants.InvalidEntityHandleSource2)
	}
	if flags, ok := intValue(pawn, "m_fFlags"); ok {
		s.ducking = boolText(common.PlayerFlags(flags).Ducking())
	}
	if scoped, ok := intValue(pawn, "m_bIsScoped"); ok {
		s.scoped = boolText(scoped != 0)
	}
	if angle, ok := pawn.PropertyValue("m_pAimPunchServices.m_unpredictableBaseAngle"); ok {
		if v, isAngle := angle.Any.([3]float32); isAngle {
			for i := range v {
				s.punch[i] = float32Text(v[i])
			}
			s.punchBaseTick = propertyText(pawn, "m_pAimPunchServices.m_unpredictableBaseTick")
		}
	}
	return s
}

func itemDefinition(entity *sendtables.Entity) int64 {
	for _, name := range []string{"m_iItemDefinitionIndex", "m_AttributeManager.m_Item.m_iItemDefinitionIndex"} {
		if def, ok := intValue(entity, name); ok {
			return def
		}
	}
	return -1
}

func firingWeapon(player *common.Player, def int64) *sendtables.Entity {
	if active := player.ActiveWeapon(); active != nil && active.Entity != nil && itemDefinition(active.Entity) == def {
		return active.Entity
	}
	for _, held := range player.Weapons() {
		if held != nil && held.Entity != nil && itemDefinition(held.Entity) == def {
			return held.Entity
		}
	}
	return nil
}

func registerShots(parser *demoinfocs.Parser, shots *csvFile[shotRow], writeErr *error) map[string]int {
	counts := map[string]int{}
	type pendingShot struct {
		tick   int
		player *common.Player
		source string
		weapon string
	}
	var pending []pendingShot
	// A record arrives ahead of its tick's entity update: on arrival the entities hold the tick before.
	type pendingFireBullets struct {
		tick         int
		player       *common.Player
		pawn, weapon *sendtables.Entity
		weaponName   string
		row          fireBulletsRow
	}
	var pendingFB []pendingFireBullets
	lastClip := map[uint64]int{}
	clipOf := func(player *common.Player) (int, bool) {
		weapon := player.ActiveWeapon()
		if weapon == nil || weapon.Entity == nil {
			return 0, false
		}
		return weapon.AmmoInMagazine(), true
	}
	write := func(player *common.Player, source, weapon string) {
		if player == nil || player.SteamID64 == 0 || *writeErr != nil {
			return
		}
		pending = append(pending, pendingShot{parser.GameState().IngameTick(), player, source, weapon})
	}
	parser.RegisterEventHandler(func(events.FrameDone) {
		for _, shot := range pending {
			if *writeErr != nil {
				return
			}
			before, seen := lastClip[shot.player.SteamID64]
			now, ok := clipOf(shot.player)
			dry := "0"
			if seen && ok && before == 0 && now == 0 {
				dry = "1"
			}
			*writeErr = shots.Write(shotRow{tick: shot.tick, steamID: shot.player.SteamID64, source: shot.source,
				weapon: shot.weapon, dry: dry})
			counts[shot.source]++
			if dry == "1" {
				counts[shot.source+" dry"]++
			}
		}
		pending = pending[:0]

		entities := parser.GameState().Entities()
		for _, shot := range pendingFB {
			if *writeErr != nil {
				return
			}
			fb := shot.row
			if entities[shot.pawn.ID()] == shot.pawn {
				weapon := shot.weapon
				if weapon != nil && entities[weapon.ID()] != weapon {
					weapon = nil
				}
				fb.after = readFireBulletsState(shot.pawn, weapon)
				fb.predictableTick = propertyText(shot.pawn, "m_pAimPunchServices.m_predictableBaseTick")
				fb.predictableInterp = propertyFloat32(shot.pawn, "m_pAimPunchServices.m_predictableBaseTickInterpAmount")
				lifeState, okLife := intValue(shot.pawn, "m_lifeState")
				health, okHealth := intValue(shot.pawn, "m_iHealth")
				fb.died = boolText((okLife && lifeState != 0) || (okHealth && health <= 0))
			}
			*writeErr = shots.Write(shotRow{tick: shot.tick, steamID: shot.player.SteamID64, source: "fire_bullets",
				weapon: shot.weaponName, dry: "0", fb: &fb})
			counts["fire_bullets"]++
			if fb.died == "1" {
				counts["fire_bullets died"]++
			}
		}
		pendingFB = pendingFB[:0]
		for _, player := range parser.GameState().Participants().Playing() {
			if clip, ok := clipOf(player); ok {
				lastClip[player.SteamID64] = clip
			} else {
				delete(lastClip, player.SteamID64)
			}
		}
	})

	parser.RegisterEventHandler(func(e events.WeaponFire) {
		if e.Weapon != nil && isGun(e.Weapon.Type) {
			write(e.Shooter, "last_shot_time", e.Weapon.Type.String())
		}
	})

	parser.RegisterEventHandler(func(e events.GenericGameEvent) {
		if e.Name != "weapon_fire" {
			return
		}
		weapon := e.Data["weapon"].GetValString()
		if !isGun(common.MapEquipment(weapon)) {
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
		write(player, "game_event", weapon)
	})

	parser.RegisterNetMessageHandler(func(m *msg.CMsgTEFireBullets) {
		if *writeErr != nil {
			return
		}
		def := int64(m.GetItemDefIndex())
		equipment := common.EquipmentIndexMapping[uint64(def)]
		// An unknown definition counts: a gun newer than demoinfocs.
		if !isGun(equipment) && equipment.Class() != common.EqClassUnknown {
			counts["fire_bullets not a gun"]++
			return
		}
		player := parser.GameState().Participants().FindByPawnHandle(uint64(m.GetPlayer()))
		pawn := player.PlayerPawnEntity()
		if player == nil || player.SteamID64 == 0 || pawn == nil {
			counts["fire_bullets without a shooter"]++
			return
		}
		fb := fireBulletsRow{itemDef: strconv.FormatInt(def, 10), mode: strconv.Itoa(int(m.GetMode())),
			inaccuracy: float32Text(m.GetInaccuracy()), spread: float32Text(m.GetSpread()),
			recoilIndex: float32Text(m.GetRecoilIndex()), hasExtra: "0", pawn: strconv.Itoa(pawn.ID())}
		if extra := m.GetExtra(); extra != nil {
			punch := extra.GetAimPunch()
			fb.hasExtra, fb.move, fb.air = "1", float32Text(extra.GetInaccuracyMove()), float32Text(extra.GetInaccuracyAir())
			fb.aimPunchPitch, fb.aimPunchYaw = float32Text(punch.GetX()), float32Text(punch.GetY())
		}
		weapon := firingWeapon(player, def)
		if weapon == nil {
			counts["fire_bullets without the weapon"]++
		}
		if n, ok := intValue(player.Entity, "m_pActionTrackingServices.m_iDeaths"); ok {
			fb.deaths = strconv.FormatInt(n, 10)
		}
		fb.before = readFireBulletsState(pawn, weapon)
		pendingFB = append(pendingFB, pendingFireBullets{tick: parser.GameState().IngameTick(), player: player,
			pawn: pawn, weapon: weapon, weaponName: equipment.String(), row: fb})
	})
	return counts
}

func run(demoPath, outPath, commandsPath, shotsPath, roundsPath, hurtsPath string) (err error) {
	in, err := os.Open(demoPath)
	if err != nil {
		return err
	}
	defer in.Close()

	out, err := createCSV(outPath, tickColumns)
	if err != nil {
		return err
	}
	defer func() { err = errors.Join(err, out.Close()) }()

	options := []option.Option{option.EagerVelocityTracking(true)}
	if commandsPath != "" {
		options = append(options, option.UserCmdParsing(option.UserCmdParsingFull))
	}
	parser := demoinfocs.NewParser(in, options...)
	defer parser.Close()

	var writeErr error
	commandRows := 0
	if commandsPath != "" {
		// Not err: a shadowed err would drop the deferred close's error.
		commands, createErr := createCSV(commandsPath, []column[events.UserCmd]{
			{"tick", func(events.UserCmd) string { return strconv.Itoa(parser.GameState().IngameTick()) }},
			{"steamid", func(e events.UserCmd) string { return strconv.FormatUint(e.Player.SteamID64, 10) }},
			{"server_tick_executed", func(e events.UserCmd) string { return strconv.Itoa(int(e.ServerTickExecuted)) }},
			{"cmd_number", func(e events.UserCmd) string { return strconv.Itoa(int(e.CommandNumber)) }},
			{"client_tick", func(e events.UserCmd) string { return strconv.Itoa(int(e.ClientTick)) }},
			{"buttons", func(e events.UserCmd) string {
				return strconv.FormatUint(e.Command.GetBase().GetButtonsPb().GetButtonstate1(), 10)
			}},
			// How far ahead of the server the client ran, in 1/256 ticks; empty when the command doesn't say.
			{"prediction_offset_x256", func(e events.UserCmd) string {
				if base := e.Command.GetBase(); base != nil && base.PredictionOffsetTicksX256 != nil {
					return strconv.FormatUint(uint64(base.GetPredictionOffsetTicksX256()), 10)
				}
				return ""
			}},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, commands.Close()) }()

		parser.RegisterEventHandler(func(e events.UserCmd) {
			if e.Player == nil || e.Player.SteamID64 == 0 || e.Command == nil || writeErr != nil {
				return
			}
			writeErr = commands.Write(e)
			commandRows++
		})
	}

	var shotCounts map[string]int
	if shotsPath != "" {
		shots, createErr := createCSV(shotsPath, shotColumns)
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, shots.Close()) }()
		shotCounts = registerShots(parser, shots, &writeErr)
	}

	roundRows := 0
	if roundsPath != "" {
		rounds, createErr := createCSV(roundsPath, []column[*demoinfocs.GameState]{
			{"tick", func(state *demoinfocs.GameState) string { return strconv.Itoa(state.IngameTick()) }},
			{"total_rounds_played", func(state *demoinfocs.GameState) string {
				return strconv.Itoa(state.TotalRoundsPlayed())
			}},
			{"warmup", func(state *demoinfocs.GameState) string { return strconv.FormatBool(state.IsWarmupPeriod()) }},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, rounds.Close()) }()

		parser.RegisterEventHandler(func(events.RoundStart) {
			if writeErr != nil {
				return
			}
			writeErr = rounds.Write(parser.GameState())
			roundRows++
		})
	}

	hurtRows := 0
	if hurtsPath != "" {
		hurts, createErr := createCSV(hurtsPath, []column[events.PlayerHurt]{
			{"tick", func(events.PlayerHurt) string { return strconv.Itoa(parser.GameState().IngameTick()) }},
			{"steamid", func(e events.PlayerHurt) string { return strconv.FormatUint(e.Player.SteamID64, 10) }},
			{"attacker", func(e events.PlayerHurt) string {
				if e.Attacker == nil {
					return ""
				}
				return strconv.FormatUint(e.Attacker.SteamID64, 10)
			}},
			{"weapon", func(e events.PlayerHurt) string { return e.WeaponString }},
			{"health_damage", func(e events.PlayerHurt) string { return strconv.Itoa(e.HealthDamage) }},
			{"armor_damage", func(e events.PlayerHurt) string { return strconv.Itoa(e.ArmorDamage) }},
			{"health", func(e events.PlayerHurt) string { return strconv.Itoa(e.Health) }},
			{"hitgroup", func(e events.PlayerHurt) string { return strconv.Itoa(int(e.HitGroup)) }},
			{"team", func(e events.PlayerHurt) string { return strconv.Itoa(int(e.Player.Team)) }},
			{"attacker_team", func(e events.PlayerHurt) string {
				if e.Attacker == nil {
					return ""
				}
				return strconv.Itoa(int(e.Attacker.Team))
			}},
			{"gun", func(e events.PlayerHurt) string {
				if e.Weapon != nil && isGun(e.Weapon.Type) {
					return "1"
				}
				return "0"
			}},
		})
		if createErr != nil {
			return createErr
		}
		defer func() { err = errors.Join(err, hurts.Close()) }()

		parser.RegisterEventHandler(func(e events.PlayerHurt) {
			if e.Player == nil || e.Player.SteamID64 == 0 || writeErr != nil {
				return
			}
			writeErr = hurts.Write(e)
			hurtRows++
		})
	}

	var fileHeader *msg.CDemoFileHeader
	parser.RegisterNetMessageHandler(func(m *msg.CDemoFileHeader) {
		fileHeader = m
	})

	warnings := map[events.WarnType]int{}
	parser.RegisterEventHandler(func(e events.ParserWarn) {
		warnings[e.Type]++
	})

	lastTick := -1
	rows := 0
	parser.RegisterEventHandler(func(events.FrameDone) {
		state := parser.GameState()
		tick := state.IngameTick()
		if tick == lastTick || tick <= 0 || writeErr != nil {
			return
		}
		lastTick = tick

		for _, player := range state.Participants().Playing() {
			row, ok := newTickRow(player, tick, parser.CurrentFrame(), state.IsFreezetimePeriod())
			if !ok {
				continue
			}
			if writeErr = out.Write(row); writeErr != nil {
				return
			}
			rows++
		}
	})

	parseErr := parser.ParseToEnd(context.Background())
	if writeErr != nil {
		return writeErr
	}
	if parseErr != nil && !errors.Is(parseErr, demoinfocs.ErrUnexpectedEndOfDemo) {
		return fmt.Errorf("parsing %s: %w", demoPath, parseErr)
	}

	fmt.Printf("%s: map %s, protocol %d, build %d, server %q, tick rate %.0f, %d rows up to tick %d", demoPath,
		fileHeader.GetMapName(), fileHeader.GetPatchVersion(), fileHeader.GetBuildNum(), fileHeader.GetServerName(),
		parser.TickRate(), rows, lastTick)
	if commandsPath != "" {
		fmt.Printf(", %d user commands", commandRows)
	}
	if shotsPath != "" {
		fmt.Printf(", %d gun shots from m_fLastShotTime, %d weapon_fire game events (%d and %d on an empty magazine), "+
			"%d FireBullets records (%d on the tick the shooter died)",
			shotCounts["last_shot_time"], shotCounts["game_event"], shotCounts["last_shot_time dry"],
			shotCounts["game_event dry"], shotCounts["fire_bullets"], shotCounts["fire_bullets died"])
		for _, kind := range []string{"fire_bullets not a gun", "fire_bullets without a shooter",
			"fire_bullets without the weapon"} {
			if shotCounts[kind] > 0 {
				fmt.Printf(", %s: %d", kind, shotCounts[kind])
			}
		}
	}
	if roundsPath != "" {
		fmt.Printf(", %d round starts", roundRows)
	}
	if hurtsPath != "" {
		fmt.Printf(", %d player_hurt events", hurtRows)
	}
	if parseErr != nil {
		fmt.Print(" (demo ends abruptly)")
	}
	fmt.Println()
	for kind, count := range warnings {
		fmt.Printf("  parser warning %s: %d\n", warningName(kind), count)
	}

	return nil
}

func warningName(kind events.WarnType) string {
	switch kind {
	case events.WarnTypeUserCommandDeltaDecodeFailed:
		return "user command delta can't be decoded (buttons unknown until the next full command)"
	case events.WarnTypeUserCommandBaselineMissing:
		return "user command delta without a baseline (buttons unknown until the next full command)"
	case events.WarnTypeUserCommandBaselineMismatch:
		return "user command baseline mismatch"
	case events.WarnTypePacketEntitiesPanic:
		return "entity update skipped"
	case events.WarnTypeMissingItemDefinitionIndex:
		return "weapon without an item definition index"
	case events.WarnTypeMissingNetMessageDecryptionKey:
		return "encrypted net message skipped, no key (Valve servers encrypt some messages such as chat; not compared)"
	default:
		return fmt.Sprintf("type %d", kind)
	}
}

type tickRow struct {
	player              *common.Player
	pawn                *sendtables.Entity
	weapon              *sendtables.Entity
	tick, frame         int
	freezetime          bool
	x, y, z, vx, vy, vz float64
	hasVelocityProperty bool
}

func newTickRow(player *common.Player, tick, frame int, freezetime bool) (tickRow, bool) {
	pawn := player.PlayerPawnEntity()
	if pawn == nil || player.SteamID64 == 0 {
		return tickRow{}, false
	}
	position, velocity := player.Position(), player.Velocity()
	row := tickRow{player: player, pawn: pawn, tick: tick, frame: frame, freezetime: freezetime,
		x: position.X, y: position.Y, z: position.Z, vx: velocity.X, vy: velocity.Y, vz: velocity.Z}
	_, row.hasVelocityProperty = pawn.PropertyValue("m_vecVelocity.m_vecX")
	if weapon := player.ActiveWeapon(); weapon != nil && weapon.Entity != nil {
		row.weapon = weapon.Entity
	}
	return row, true
}

func weaponColumn(name string, value func(weapon *sendtables.Entity) string) column[tickRow] {
	return column[tickRow]{name, func(r tickRow) string {
		if r.weapon == nil {
			return ""
		}
		return value(r.weapon)
	}}
}

var tickColumns = []column[tickRow]{
	{"tick", func(r tickRow) string { return strconv.Itoa(r.tick) }},
	{"frame", func(r tickRow) string { return strconv.Itoa(r.frame) }},
	{"steamid", func(r tickRow) string { return strconv.FormatUint(r.player.SteamID64, 10) }},
	{"name", func(r tickRow) string { return r.player.Name }},
	{"team", func(r tickRow) string { return strconv.Itoa(int(r.player.Team)) }},
	{"alive", func(r tickRow) string { return boolText(r.player.IsAlive()) }},
	{"x", func(r tickRow) string { return float(r.x) }},
	{"y", func(r tickRow) string { return float(r.y) }},
	{"z", func(r tickRow) string { return float(r.z) }},
	{"vx", func(r tickRow) string { return float(r.vx) }},
	{"vy", func(r tickRow) string { return float(r.vy) }},
	{"vz", func(r tickRow) string { return float(r.vz) }},
	{"speed", func(r tickRow) string { return float(math.Hypot(r.vx, r.vy)) }},
	{"velocity_prop", func(r tickRow) string { return boolText(r.hasVelocityProperty) }},
	weaponColumn("weapon_def", func(weapon *sendtables.Entity) string {
		return propertyText(weapon, "m_iItemDefinitionIndex")
	}),
	weaponColumn("weapon_class", func(weapon *sendtables.Entity) string { return weapon.ServerClass().Name() }),
	weaponColumn("weapon_mode", func(weapon *sendtables.Entity) string { return propertyText(weapon, "m_weaponMode") }),
	{"is_scoped", func(r tickRow) string { return boolText(r.player.IsScoped()) }},
	weaponColumn("accuracy_penalty", func(weapon *sendtables.Entity) string {
		return propertyText(weapon, "m_fAccuracyPenalty")
	}),
	{"buttons", func(r tickRow) string { return strconv.FormatUint(r.player.ButtonsPressedState, 10) }},
	{"ducking", func(r tickRow) string { return boolText(r.player.IsDucking()) }},
	{"walking", func(r tickRow) string { return boolText(r.player.IsWalking()) }},
	{"freezetime", func(r tickRow) string { return boolText(r.freezetime) }},
	{"airborne", func(r tickRow) string { return boolText(r.player.IsAirborne()) }},
	{"velocity_modifier", func(r tickRow) string { return propertyTextPrecise(r.pawn, "m_flVelocityModifier") }},
}

func propertyText(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}

	switch v := value.Any.(type) {
	case float32:
		return float(float64(v))
	case float64:
		return float(v)
	default:
		return fmt.Sprint(v)
	}
}

func propertyTextPrecise(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}
	if v, isFloat := value.Any.(float32); isFloat {
		return strconv.FormatFloat(float64(v), 'f', 6, 64)
	}
	return propertyText(entity, name)
}

func intValue(entity *sendtables.Entity, name string) (int64, bool) {
	if entity == nil {
		return 0, false
	}
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return 0, false
	}
	switch v := value.Any.(type) {
	case int8:
		return int64(v), true
	case int16:
		return int64(v), true
	case int32:
		return int64(v), true
	case int64:
		return v, true
	case uint8:
		return int64(v), true
	case uint16:
		return int64(v), true
	case uint32:
		return int64(v), true
	case uint64:
		return int64(v), true
	case bool:
		if v {
			return 1, true
		}
		return 0, true
	}
	return 0, false
}

func float32Text(v float32) string {
	return strconv.FormatFloat(float64(v), 'g', -1, 32)
}

func propertyFloat32(entity *sendtables.Entity, name string) string {
	value, ok := entity.PropertyValue(name)
	if !ok || value.Any == nil {
		return ""
	}
	if v, isFloat := value.Any.(float32); isFloat {
		return float32Text(v)
	}
	return propertyText(entity, name)
}

func float(v float64) string {
	return strconv.FormatFloat(v, 'f', 3, 64)
}

func boolText(b bool) string {
	if b {
		return "1"
	}
	return "0"
}
