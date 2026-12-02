package kernel

import (
	"reflect"
	"strings"
	"testing"
)

type contendedFirst int32

type contendedSecond int32

type contendedThird int32

func TestTwoReadersOfOneResourceDoNotContend(t *testing.T) {
	k, _ := spawnTestKernel(t, func(c *Configurator) {
		c.InitResource(contendedFirst(0))
		c.RegisterTask1(func(*Kernel, NoArg, Read[contendedFirst]) NoResult { return NoResult{} })
		c.RegisterTask1(func(*Kernel, NoArg, Read[contendedFirst]) NoResult { return NoResult{} })
	})
	if got := k.Describe().Contention; !reflect.DeepEqual(got, ContentionDescription{}) {
		t.Fatalf("Contention is %+v, want none", got)
	}
}

func TestAWriterAndAReaderOfOneResourceContend(t *testing.T) {
	k, _ := spawnTestKernel(t, func(c *Configurator) {
		c.InitResource(contendedFirst(0))
		c.RegisterTask1(func(*Kernel, NoArg, Write[contendedFirst]) NoResult { return NoResult{} })
		c.RegisterTask1(func(*Kernel, NoArg, Read[contendedFirst]) NoResult { return NoResult{} })
	})
	first := reflect.TypeFor[contendedFirst]()
	want := ContentionDescription{
		Contended: true,
		Resources: []ResourceContention{{Type: first, PairCount: 1, Writers: []int{0}, ReaderCount: 1}},
		TaskPairs: []TaskPairContention{{First: 0, Second: 1, Resources: []reflect.Type{first}}},
	}
	if got := k.Describe().Contention; !reflect.DeepEqual(got, want) {
		t.Fatalf("Contention is %+v, want %+v", got, want)
	}
}

func TestAKernelWithNoTasksIsNotContended(t *testing.T) {
	k, _ := spawnTestKernel(t, func(c *Configurator) {
		c.InitResource(contendedFirst(0))
	})
	if k.Describe().Contention.Contended {
		t.Fatal("a kernel with no tasks is contended")
	}
}

// Six tasks write the first resource, initialized last, so fifteen pairs
// contend on it and it ranks above the second, on which only the last two
// contend, one writing it and one reading it. That pair shares two resources,
// so it leads the pairs, and the others follow in the order registered; two
// readers of the third contend on nothing.
func TestContentionRanksResourcesAndListsTheTenPairsSharingTheMost(t *testing.T) {
	k, _ := spawnTestKernel(t, func(c *Configurator) {
		c.InitResource(contendedThird(0))
		c.InitResource(contendedSecond(0))
		c.InitResource(contendedFirst(0))
		for range 4 {
			c.RegisterTask1(func(*Kernel, NoArg, Write[contendedFirst]) NoResult { return NoResult{} })
		}
		c.RegisterTask2(func(*Kernel, NoArg, Write[contendedFirst], Write[contendedSecond]) NoResult { return NoResult{} })
		c.RegisterTask2(func(*Kernel, NoArg, Write[contendedFirst], Read[contendedSecond]) NoResult { return NoResult{} })
		c.RegisterTask1(func(*Kernel, NoArg, Read[contendedThird]) NoResult { return NoResult{} })
		c.RegisterTask1(func(*Kernel, NoArg, Read[contendedThird]) NoResult { return NoResult{} })
	})
	first := reflect.TypeFor[contendedFirst]()
	second := reflect.TypeFor[contendedSecond]()
	sharingFirst := []reflect.Type{first}
	want := ContentionDescription{
		Contended: true,
		Resources: []ResourceContention{
			{Type: first, PairCount: 15, Writers: []int{0, 1, 2, 3, 4, 5}},
			{Type: second, PairCount: 1, Writers: []int{4}, ReaderCount: 1},
		},
		TaskPairs: []TaskPairContention{
			{First: 4, Second: 5, Resources: []reflect.Type{second, first}},
			{First: 0, Second: 1, Resources: sharingFirst},
			{First: 0, Second: 2, Resources: sharingFirst},
			{First: 0, Second: 3, Resources: sharingFirst},
			{First: 0, Second: 4, Resources: sharingFirst},
			{First: 0, Second: 5, Resources: sharingFirst},
			{First: 1, Second: 2, Resources: sharingFirst},
			{First: 1, Second: 3, Resources: sharingFirst},
			{First: 1, Second: 4, Resources: sharingFirst},
			{First: 1, Second: 5, Resources: sharingFirst},
		},
		OmittedTaskPairCount: 5,
	}
	if got := k.Describe().Contention; !reflect.DeepEqual(got, want) {
		t.Fatalf("Contention is\n%+v\nwant\n%+v", got, want)
	}
}

func TestDescriptionStringCountsThePairsNotListed(t *testing.T) {
	first := reflect.TypeFor[contendedFirst]()
	description := Description{
		Tasks: []TaskDescription{{Name: "game.move"}, {Name: "game.push"}, {Name: "game.look"}},
		Contention: ContentionDescription{
			Contended:            true,
			Resources:            []ResourceContention{{Type: first, PairCount: 3, Writers: []int{0, 1}, ReaderCount: 1}},
			TaskPairs:            []TaskPairContention{{First: 0, Second: 1, Resources: []reflect.Type{first}}},
			OmittedTaskPairCount: 2,
		},
	}
	want := `contention, the tasks that never run at the same time because one writes a resource the other reads or writes, which is how shared state works and not a defect:
  resources, the one the most task pairs contend on first, each with the tasks writing it and how many read it:
    kernel.contendedFirst: 3 pairs, written by game.move, game.push, read by 1 task
  task pairs, the pair sharing the most resources first, each with the resources it contends on:
    game.move and game.push: kernel.contendedFirst
    and 2 pairs not listed
`
	if got := description.String(); !strings.Contains(got, want) {
		t.Fatalf("String wrote\n%s\nwant it to hold\n%s", got, want)
	}
}
