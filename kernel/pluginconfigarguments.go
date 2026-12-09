package kernel

import (
	"bytes"
	"encoding"
	"encoding/json"
	"fmt"
	"maps"
	"reflect"
	"slices"
	"strconv"
	"strings"
	"time"
)

// pluginConfigArguments is the config arguments naming one plugin of a spawn,
// handed to its Init in place of its config part. PluginConfigOrDefault
// unwraps the part, sets the arguments' fields on a copy of it and records
// how that went in err, for the spawn to check once Init returns.
type pluginConfigArguments struct {
	plugin    PluginName
	given     any
	arguments []configArgument
	// err is why the arguments fail the spawn: until PluginConfigOrDefault
	// takes them, that the plugin reads no config, and then the first argument
	// it could not set, or nil.
	err error
}

// newPluginConfigArguments answers the arguments naming plugin, given beside
// its config part given, failing until PluginConfigOrDefault takes them.
func newPluginConfigArguments(plugin PluginName, given any, arguments []configArgument) *pluginConfigArguments {
	return &pluginConfigArguments{
		plugin:    plugin,
		given:     given,
		arguments: arguments,
		err:       fmt.Errorf("kernel: plugin %q reads no config, given --config %s=%s", plugin, arguments[0].key, arguments[0].value),
	}
}

// apply sets each argument's field of config, the plugin's config copied, in
// order, so a later argument for one field wins, and records the first that
// cannot be set, naming its key and value, in err.
func (p *pluginConfigArguments) apply(config reflect.Value) {
	p.err = nil
	for _, argument := range p.arguments {
		var err error
		if path := strings.TrimPrefix(strings.TrimPrefix(argument.key, string(p.plugin)), "/"); path == "" {
			err = fmt.Errorf("it names no field")
		} else {
			err = setConfigField(config, strings.Split(path, "/"), argument.value)
		}
		if err != nil {
			p.err = fmt.Errorf("kernel: plugin %q cannot take --config %s=%s: %w", p.plugin, argument.key, argument.value, err)
			return
		}
	}
}

// setConfigField sets the field of config at path, each step a field's name as
// encoding/json matches it, from value. A pointer on the way is pointed at a
// copy of what it pointed at, so nothing the caller's config points at is
// written.
func setConfigField(config reflect.Value, path []string, value string) error {
	field := config
	for _, name := range path {
		field = unsharedPointee(field)
		if field.Kind() != reflect.Struct {
			return fmt.Errorf("a %v has no field %s", field.Type(), name)
		}
		structField, found := configField(field.Type(), name)
		if !found {
			return fmt.Errorf("%v has no field %s", field.Type(), name)
		}
		for _, index := range structField.Index {
			if !field.CanSet() {
				return fmt.Errorf("%v's field %s cannot be set", config.Type(), name)
			}
			field = unsharedPointee(field).Field(index)
		}
	}
	return setConfigValue(field, value)
}

// setConfigValue sets field from value, decoded by encoding/json, a slice or a
// map replaced whole. A value that is not JSON is taken as a JSON string. Where
// encoding/json falls short, field's own type decides: JSON null sets the zero
// value; a time.Duration takes time.ParseDuration's text, quoted or not; an
// integer type that unmarshals text, as an enum does, takes a number as well,
// which encoding/json refuses it; and a struct takes a JSON object a field at
// a time, so each of those fields is set as a field of a path is. These hold
// for field and the fields of an object given it, not for the elements of a
// slice or a map.
func setConfigValue(field reflect.Value, value string) error {
	valueJSON := bytes.TrimSpace([]byte(value))
	if !json.Valid(valueJSON) {
		valueJSON, _ = json.Marshal(value)
	}
	if string(valueJSON) == "null" {
		field.SetZero()
		return nil
	}
	field = unsharedPointee(field)
	var durationText string
	if field.Type() == reflect.TypeFor[time.Duration]() && json.Unmarshal(valueJSON, &durationText) == nil {
		duration, err := time.ParseDuration(durationText)
		if err != nil {
			return err
		}
		field.SetInt(int64(duration))
		return nil
	}
	_, unmarshalsText := field.Addr().Interface().(encoding.TextUnmarshaler)
	switch {
	case unmarshalsText && field.CanInt():
		if number, err := strconv.ParseInt(string(valueJSON), 10, 64); err == nil {
			if field.OverflowInt(number) {
				return fmt.Errorf("%d overflows a %v", number, field.Type())
			}
			field.SetInt(number)
			return nil
		}
	case unmarshalsText && field.CanUint():
		if number, err := strconv.ParseUint(string(valueJSON), 10, 64); err == nil {
			if field.OverflowUint(number) {
				return fmt.Errorf("%d overflows a %v", number, field.Type())
			}
			field.SetUint(number)
			return nil
		}
	case field.Kind() == reflect.Struct && valueJSON[0] == '{':
		if _, unmarshals := field.Addr().Interface().(json.Unmarshaler); !unmarshals {
			var fieldValues map[string]json.RawMessage
			if err := json.Unmarshal(valueJSON, &fieldValues); err != nil {
				return err
			}
			for _, name := range slices.Sorted(maps.Keys(fieldValues)) {
				if err := setConfigField(field, []string{name}, string(fieldValues[name])); err != nil {
					return err
				}
			}
			return nil
		}
	case field.Kind() == reflect.Slice, field.Kind() == reflect.Map:
		field.SetZero()
	}
	decoder := json.NewDecoder(bytes.NewReader(valueJSON))
	decoder.DisallowUnknownFields()
	return decoder.Decode(field.Addr().Interface())
}

// configField answers the field of t that name names, as encoding/json
// matches a JSON object's key: by its json tag's name, or else its Go name,
// exactly, or else ignoring case. A struct embedded without a tag is no field
// of its own: its fields are t's.
func configField(t reflect.Type, name string) (reflect.StructField, bool) {
	var foldedMatch reflect.StructField
	foundFolded := false
	for _, field := range reflect.VisibleFields(t) {
		tagName, _, _ := strings.Cut(field.Tag.Get("json"), ",")
		embeddedType := field.Type
		if embeddedType.Kind() == reflect.Pointer {
			embeddedType = embeddedType.Elem()
		}
		if !field.IsExported() || tagName == "-" || (field.Anonymous && tagName == "" && embeddedType.Kind() == reflect.Struct) {
			continue
		}
		fieldName := field.Name
		if tagName != "" {
			fieldName = tagName
		}
		if fieldName == name {
			return field, true
		}
		if !foundFolded && strings.EqualFold(fieldName, name) {
			foldedMatch = field
			foundFolded = true
		}
	}
	return foldedMatch, foundFolded
}

// unsharedPointee answers value, unless it is a pointer: then it points value
// at a copy of what it points at, or at a new zero value when it is nil, and
// answers the copy, through every pointer in turn. What is set through the
// answer so never reaches the caller's config.
func unsharedPointee(value reflect.Value) reflect.Value {
	for value.Kind() == reflect.Pointer {
		pointeeCopy := reflect.New(value.Type().Elem())
		if !value.IsNil() {
			pointeeCopy.Elem().Set(value.Elem())
		}
		value.Set(pointeeCopy)
		value = pointeeCopy.Elem()
	}
	return value
}
